//! Asks a relay from outside, as kapc does.

use std::net::{IpAddr, SocketAddr};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use axum::Router;
use axum::extract::Request;
use axum::routing::get;
use futures_util::{SinkExt, StreamExt};
use kapc_relay::{Limits, Relay};
use tokio::net::{TcpListener, TcpStream};
use tokio::time::{sleep, timeout};
use tokio_tungstenite::tungstenite::client::IntoClientRequest;
use tokio_tungstenite::tungstenite::{Error, Message};
use tokio_tungstenite::{MaybeTlsStream, WebSocketStream, connect_async};

const SOON: Duration = Duration::from_millis(200);
const HOME: &str = "203.0.113.7";
const ELSEWHERE: &str = "198.51.100.9";
const PACKET: usize = 1000;
const PACKETS: usize = 100;

fn ip_of(request: &Request) -> Option<IpAddr> {
    request.headers().get("ip")?.to_str().ok()?.parse().ok()
}

struct Server {
    at: SocketAddr,
    log: Arc<Mutex<Vec<String>>>,
}

impl Server {
    async fn start(limits: Limits) -> Self {
        let log = Arc::<Mutex<Vec<String>>>::default();
        let lines = Arc::clone(&log);
        let relay = Relay::new(move || limits, move |line| lines.lock().unwrap().push(line.into()));
        let router = Router::new().fallback(get(async move |request: Request| {
            let ip = ip_of(&request);
            relay.join(request, ip).await
        }));
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let at = listener.local_addr().unwrap();
        tokio::spawn(axum::serve(listener, router).into_future());
        Self { at, log }
    }

    async fn open(&self, ip: &str) -> Result<Socket, Error> {
        let mut request = format!("ws://{}/", self.at).into_client_request()?;
        request.headers_mut().insert("ip", ip.parse().unwrap());
        Ok(connect_async(request).await?.0)
    }

    /// The status and the text of an answer that is not a WebSocket.
    async fn refusal(&self, ip: &str) -> (u16, String) {
        match self.open(ip).await {
            Err(Error::Http(answer)) => {
                let text = String::from_utf8(answer.body().clone().unwrap_or_default()).unwrap();
                (answer.status().as_u16(), text)
            }
            other => panic!("it was not refused: {other:?}"),
        }
    }

    async fn join(&self, ip: &str, secret: u8) -> Computer {
        let mut socket = self.open(ip).await.unwrap();
        socket.send(Message::binary(vec![secret; 32])).await.unwrap();
        let address = next(&mut socket).await.unwrap();
        Computer { socket, address }
    }

    fn logged(&self, part: &str) -> usize {
        self.log.lock().unwrap().iter().filter(|line| line.contains(part)).count()
    }
}

type Socket = WebSocketStream<MaybeTlsStream<TcpStream>>;

async fn next(socket: &mut Socket) -> Option<Vec<u8>> {
    loop {
        match timeout(SOON, socket.next()).await.ok()?? {
            Ok(Message::Binary(message)) => return Some(message.to_vec()),
            Ok(Message::Ping(_)) => {}
            _ => return None,
        }
    }
}

struct Computer {
    socket: Socket,
    address: Vec<u8>,
}

impl Computer {
    async fn send(&mut self, to: &Self, packet: &[u8]) {
        self.socket.send(Message::binary([&to.address, packet].concat())).await.unwrap();
    }
}

#[tokio::test]
async fn packets_arrive_with_the_address_of_whoever_sent_them() {
    let server = Server::start(Limits::default()).await;
    let mut one = server.join(HOME, 1).await;
    let mut other = server.join(ELSEWHERE, 2).await;
    for packet in 0..100 {
        one.send(&other, &[packet]).await;
    }
    for packet in 0..100 {
        let expected = [one.address.as_slice(), &[packet]].concat();
        assert_eq!(next(&mut other.socket).await, Some(expected));
    }
    assert_eq!(server.join(HOME, 1).await.address, one.address);
}

#[tokio::test]
async fn whoever_connects_hears_of_the_address_nearby() {
    let near = "http://192.168.1.5:7072";
    let relay = Relay::new(Limits::default, |_| {}).also_at(near.parse().unwrap());
    let router = Router::new().fallback(get(async move |request| relay.join(request, None).await));
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let at = listener.local_addr().unwrap();
    tokio::spawn(axum::serve(listener, router).into_future());
    let (_, answer) = connect_async(format!("ws://{at}/")).await.unwrap();
    assert_eq!(answer.headers()["kapc-near"], near);
}

#[tokio::test]
async fn one_address_cannot_take_all_places() {
    let server = Server::start(Limits { per_address: 2, computers: 4, ..Limits::default() }).await;
    let first = server.join(HOME, 1).await;
    let _second = server.join(HOME, 2).await;
    let (status, why) = server.refusal(HOME).await;
    assert_eq!(status, 429);
    assert!(why.contains("Too many computers in your network"));
    server.refusal(HOME).await;
    assert_eq!(server.logged("refused 203.0.113.7"), 1); // Not again with every try.
    // Nobody else notices, and there is a place again once one leaves.
    let _third = server.join(ELSEWHERE, 3).await;
    drop(first);
    sleep(SOON).await;
    let _fourth = server.join(HOME, 4).await;
    let _fifth = server.join(ELSEWHERE, 5).await;
    assert_eq!(server.refusal("192.0.2.1").await.0, 503);
}

#[tokio::test]
async fn all_of_an_ipv6_network_is_one_address() {
    let server = Server::start(Limits { per_address: 1, ..Limits::default() }).await;
    let _one = server.join("2001:db8:1:2::1", 1).await;
    assert_eq!(server.refusal("2001:db8:1:2:ffff::9").await.0, 429);
    let _other = server.join("2001:db8:1:3::1", 2).await;
}

#[tokio::test]
async fn nobody_can_connect_again_and_again() {
    let server = Server::start(Limits { tries: 3, ..Limits::default() }).await;
    for _ in 0..3 {
        drop(server.join(HOME, 1).await);
    }
    let (status, why) = server.refusal(HOME).await;
    assert_eq!(status, 429);
    assert!(why.contains("too often"));
}

/// How long it takes when two computers send as much as they can.
async fn time_for_two(limits: Limits, first: &str, second: &str) -> f64 {
    let server = Server::start(limits).await;
    let mut to = server.join(ELSEWHERE, 1).await;
    let mut one = server.join(first, 2).await;
    let mut other = server.join(second, 3).await;
    let start = Instant::now();
    for _ in 0..PACKETS {
        one.send(&to, &[0; PACKET]).await;
        other.send(&to, &[0; PACKET]).await;
    }
    for _ in 0..2 * PACKETS {
        assert!(next(&mut to.socket).await.is_some());
    }
    start.elapsed().as_secs_f64()
}

#[tokio::test]
async fn computers_behind_one_address_share_its_speed_and_all_share_the_total() {
    const SPEED: f64 = 200e3;
    #[allow(clippy::cast_precision_loss)]
    let together = (2 * PACKETS * PACKET) as f64 / SPEED;
    let each = Limits { speed: SPEED, ..Limits::default() };
    assert!(time_for_two(each, HOME, HOME).await > 0.7 * together);
    assert!(time_for_two(each, HOME, "192.0.2.1").await < 0.7 * together);
    let total = Limits { total_speed: SPEED, ..Limits::default() };
    assert!(time_for_two(total, HOME, "192.0.2.1").await > 0.7 * together);
}

#[tokio::test]
async fn whoever_speaks_something_else_hears_why_it_ends() {
    let server = Server::start(Limits::default()).await;
    let mut socket = server.open(HOME).await.unwrap();
    socket.send(Message::binary(vec![1; 3])).await.unwrap();
    loop {
        match socket.next().await {
            Some(Ok(Message::Close(Some(frame)))) => {
                assert!(frame.reason.contains("a secret of 32 bytes"));
                break;
            }
            Some(Ok(_)) => {}
            other => panic!("it ended without a reason: {other:?}"),
        }
    }
    assert_eq!(server.logged("it sent no secret"), 1);
}
