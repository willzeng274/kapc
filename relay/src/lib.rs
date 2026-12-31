//! Passes packets between computers that cannot reach each other, because a router or a firewall
//! is between them.
//!
//! Each computer keeps a WebSocket open. Its first message is a secret of 32 bytes, and the answer
//! is its address, which is made from that. So nobody can take the address of someone else, and it
//! stays the same after a restart. Every other message is a packet with 16 bytes in front: where it
//! goes to, and when it arrives, where it came from.
//!
//! What is in the packets is encrypted between the computers. A relay sees who talks to whom, and
//! how much.

mod visitors;

use std::collections::HashMap;
use std::net::IpAddr;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};
use std::time::Duration;

use axum::RequestExt;
use axum::body::Bytes;
use axum::extract::Request;
use axum::extract::ws::{CloseFrame, Message, WebSocket, WebSocketUpgrade, close_code};
use axum::http::{HeaderName, HeaderValue, StatusCode};
use axum::response::{IntoResponse, Response};
use futures_util::{SinkExt, StreamExt};
use sha2::{Digest, Sha256};
use tokio::sync::mpsc::{Receiver, Sender, channel};
use tokio::time::{Instant, interval, sleep_until, timeout};

use visitors::{Visit, Visitors};

type Address = [u8; 16];

const NEAR: HeaderName = HeaderName::from_static("kapc-near");
/// A key of X25519.
const SECRET: usize = 32;
/// Unique local IPv6 addresses (RFC 4193), so that they look like any other address and are never
/// sent anywhere.
const PREFIX: [u8; 4] = [0xfd, b'k', b'a', b'p'];
/// No packet is larger than the 1500 bytes of Ethernet.
const LARGEST: usize = 2048;
/// Packets for one computer. More are dropped, as on any network, and the senders slow down.
const WAITING: usize = 256;
/// Whoever does not say who it is until then only takes up room.
const PATIENCE: Duration = Duration::from_secs(10);
/// Cloudflare closes what is silent for 100 seconds.
const PING_EVERY: Duration = Duration::from_secs(30);
/// Short bursts are normal.
const AT_ONCE: Duration = Duration::from_millis(100);

/// Read again for every use, so they can change while the relay runs.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Limits {
    /// Computers that may be connected at once.
    pub computers: usize,
    /// How many of them may come from one IP address. A home or an office often has only one.
    pub per_address: usize,
    /// How often one IP address may connect in a minute.
    pub tries: u32,
    /// Bytes a second that all computers behind one IP address may send together.
    pub speed: f64,
    /// The same for all IP addresses together.
    pub total_speed: f64,
}

impl Default for Limits {
    fn default() -> Self {
        Self { computers: 2000, per_address: 20, tries: 60, speed: 4e6, total_speed: 10e6 }
    }
}

type Log = dyn Fn(&str) + Send + Sync;

/// Who is connected right now. There is nothing to keep after a restart, because everyone connects
/// again.
pub struct Relay {
    computers: Mutex<HashMap<Address, Sender<Bytes>>>,
    visitors: Arc<Visitors>,
    limits: Box<dyn Fn() -> Limits + Send + Sync>,
    log: Box<Log>,
    near: Option<HeaderValue>,
}

impl Relay {
    /// `log` gets one line for each thing that happens. Never what is in a packet.
    pub fn new(
        limits: impl Fn() -> Limits + Send + Sync + 'static,
        log: impl Fn(&str) + Send + Sync + 'static,
    ) -> Arc<Self> {
        Arc::new(Self {
            computers: Mutex::default(),
            visitors: Arc::default(),
            limits: Box::new(limits),
            log: Box::new(log),
            near: None,
        })
    }

    /// Tells everyone who connects that this relay is also at that address, for example
    /// `http://192.168.1.5:7072`. Computers in the same network then come there, without the way
    /// through the internet and back. The others cannot reach it, and stay.
    ///
    /// # Panics
    /// If someone uses the relay already.
    #[must_use]
    pub fn also_at(mut self: Arc<Self>, near: HeaderValue) -> Arc<Self> {
        Arc::get_mut(&mut self).expect("nobody uses it yet").near = Some(near);
        self
    }

    /// Answers someone who opens a WebSocket. Whoever is refused reads why in the answer. Without an
    /// IP address nobody counts this one, for example on a private network.
    pub async fn join(self: Arc<Self>, request: Request, ip: Option<IpAddr>) -> Response {
        let upgrade = match request.extract::<WebSocketUpgrade, _>().await {
            Ok(upgrade) => upgrade,
            Err(refused) => return refused.into_response(),
        };
        let limits = (self.limits)();
        if self.computers().len() >= limits.computers {
            (self.log)(&format!("refused {}: the relay is full", name_of(ip)));
            return refuse(StatusCode::SERVICE_UNAVAILABLE, "This relay is full. Try again later.");
        }
        let visit = match self.visitors.enter(ip, &limits) {
            Ok(visit) => visit,
            Err(refusal) => {
                if refusal.is_new {
                    (self.log)(&format!("refused {}: {}", name_of(ip), refusal.why));
                }
                return refuse(StatusCode::TOO_MANY_REQUESTS, refusal.why);
            }
        };
        let near = self.near.clone();
        let mut answer = upgrade.max_message_size(LARGEST).on_upgrade(move |socket| async move {
            self.serve(socket, ip, visit).await;
        });
        if let Some(near) = near {
            answer.headers_mut().insert(NEAR, near);
        }
        answer
    }

    async fn serve(&self, mut socket: WebSocket, ip: Option<IpAddr>, visit: Visit) {
        let secret = match timeout(PATIENCE, socket.recv()).await {
            Ok(Some(Ok(Message::Binary(secret)))) if secret.len() == SECRET => secret,
            _ => {
                (self.log)(&format!("closed a connection from {}: it sent no secret", name_of(ip)));
                let reason = "The first message has to be a secret of 32 bytes.".into();
                let frame = CloseFrame { code: close_code::POLICY, reason };
                let _ = socket.send(Message::Close(Some(frame))).await;
                return;
            }
        };
        let address = address_of(&secret);
        if socket.send(Message::binary(address.to_vec())).await.is_err() {
            return;
        }

        let (packets, waiting) = channel(WAITING);
        // The newest wins, because the one before may have lost its network without a word.
        self.computers().insert(address, packets.clone());
        let short = short(&address);
        (self.log)(&format!("{short} connected from {}", name_of(ip)));
        let since = Instant::now();

        let (out, arriving) = socket.split();
        let mut passed = 0;
        let why = tokio::select! {
            () = deliver(waiting, out) => "it does not take packets any more",
            why = self.collect(arriving, address, &visit, &mut passed) => why,
        };
        {
            let mut computers = self.computers();
            if computers.get(&address).is_some_and(|now| now.same_channel(&packets)) {
                computers.remove(&address);
            }
        }
        let seconds = since.elapsed().as_secs();
        (self.log)(&format!("{short} left after {seconds} s and {} KB: {why}", passed / 1000));
    }

    /// Returns why it ended.
    async fn collect(
        &self,
        mut arriving: impl StreamExt<Item = Result<Message, axum::Error>> + Unpin,
        from: Address,
        visit: &Visit,
        passed: &mut usize,
    ) -> &'static str {
        loop {
            // Anyone answers a ping, so silence means that the network is gone.
            let message = match timeout(3 * PING_EVERY, arriving.next()).await {
                Err(_) => return "it was silent",
                Ok(None | Some(Ok(Message::Close(_)))) => return "it closed the connection",
                Ok(Some(Err(_))) => return "the connection broke",
                Ok(Some(Ok(Message::Binary(message)))) => message,
                Ok(Some(Ok(_))) => continue,
            };
            let Some((to, packet)) = message.split_first_chunk::<{ size_of::<Address>() }>() else {
                return "it sent a packet without an address";
            };
            *passed += message.len();
            let found = self.computers().get(to).cloned();
            if let Some(other) = found {
                let _ = other.try_send([&from[..], packet].concat().into());
            }
            if let Some(free_at) = visit.pay(message.len(), &(self.limits)()) {
                sleep_until(free_at - AT_ONCE).await;
            }
        }
    }

    fn computers(&self) -> MutexGuard<'_, HashMap<Address, Sender<Bytes>>> {
        self.computers.lock().unwrap_or_else(PoisonError::into_inner)
    }
}

async fn deliver(mut waiting: Receiver<Bytes>, mut out: impl SinkExt<Message> + Unpin) {
    let mut ping = interval(PING_EVERY);
    loop {
        let message = tokio::select! {
            packet = waiting.recv() => match packet {
                Some(packet) => Message::Binary(packet),
                None => return,
            },
            _ = ping.tick() => Message::Ping(Bytes::new()),
        };
        if !matches!(timeout(PATIENCE, out.send(message)).await, Ok(Ok(()))) {
            return;
        }
    }
}

fn address_of(secret: &[u8]) -> Address {
    let mut address = Address::default();
    let (prefix, rest) = address.split_at_mut(PREFIX.len());
    prefix.copy_from_slice(&PREFIX);
    let hash = Sha256::digest(secret);
    rest.copy_from_slice(&hash[..rest.len()]);
    address
}

fn refuse(status: StatusCode, why: &'static str) -> Response {
    (status, why).into_response()
}

/// Enough to tell computers apart in a log.
fn short(address: &Address) -> String {
    let [_, _, _, _, a, b, c, d, ..] = *address;
    format!("{:08x}", u32::from_be_bytes([a, b, c, d]))
}

fn name_of(ip: Option<IpAddr>) -> String {
    ip.map_or_else(|| "the private network".into(), |ip| ip.to_canonical().to_string())
}
