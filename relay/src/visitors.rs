//! Keeps one IP address from taking all of a relay.

use std::collections::HashMap;
use std::net::IpAddr;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};
use std::time::Duration;

use tokio::time::Instant;

use crate::Limits;

/// The limits are for each minute.
const MINUTE: Duration = Duration::from_secs(60);

#[derive(Default)]
pub struct Visitors(Mutex<All>);

#[derive(Default)]
struct All {
    seen: HashMap<IpAddr, Seen>,
    /// As in `Seen`, for everyone together. Nothing before the first packet.
    free_at: Option<Instant>,
}

struct Seen {
    connected: usize,
    tries: u32,
    since: Instant,
    /// Whether the log says already that it was refused in this minute.
    is_noted: bool,
    /// When all that it sent would have gone out at the speed that it may have.
    free_at: Instant,
}

pub struct Refusal {
    pub why: &'static str,
    /// Otherwise the log would grow with every try.
    pub is_new: bool,
}

/// One connection. Counts until it is dropped.
pub struct Visit {
    visitors: Arc<Visitors>,
    ip: Option<IpAddr>,
}

impl Visitors {
    pub fn enter(self: &Arc<Self>, ip: Option<IpAddr>, limits: &Limits) -> Result<Visit, Refusal> {
        let Some(ip) = ip.map(network_of) else {
            return Ok(Visit { visitors: Arc::clone(self), ip: None });
        };
        let now = Instant::now();
        let mut all = self.lock();
        all.seen.retain(|_, seen| seen.connected > 0 || now - seen.since < MINUTE);
        let seen = all.seen.entry(ip).or_insert(Seen {
            connected: 0,
            tries: 0,
            since: now,
            is_noted: false,
            free_at: now,
        });
        if now - seen.since >= MINUTE {
            seen.since = now;
            seen.tries = 0;
            seen.is_noted = false;
        }
        seen.tries = seen.tries.saturating_add(1);
        let why = if seen.tries > limits.tries {
            "Your network connects to this relay too often. Try again in a minute."
        } else if seen.connected >= limits.per_address {
            "Too many computers in your network use this relay already."
        } else {
            seen.connected += 1;
            return Ok(Visit { visitors: Arc::clone(self), ip: Some(ip) });
        };
        Err(Refusal { why, is_new: !std::mem::replace(&mut seen.is_noted, true) })
    }

    fn lock(&self) -> MutexGuard<'_, All> {
        self.0.lock().unwrap_or_else(PoisonError::into_inner)
    }
}

impl Visit {
    /// Counts what was sent, and returns when that would be done at the speed that is left.
    pub fn pay(&self, bytes: usize, limits: &Limits) -> Option<Instant> {
        let now = Instant::now();
        #[allow(clippy::cast_precision_loss)] // A packet is never that large.
        let after = |free_at: Instant, speed: f64| {
            free_at.max(now) + Duration::from_secs_f64(bytes as f64 / speed.max(1.0))
        };
        let ip = self.ip?;
        let mut all = self.visitors.lock();
        let total = after(all.free_at.unwrap_or(now), limits.total_speed);
        all.free_at = Some(total);
        let seen = all.seen.get_mut(&ip)?;
        seen.free_at = after(seen.free_at, limits.speed);
        Some(seen.free_at.max(total))
    }
}

impl Drop for Visit {
    fn drop(&mut self) {
        if let Some(ip) = self.ip
            && let Some(seen) = self.visitors.lock().seen.get_mut(&ip)
        {
            seen.connected -= 1;
        }
    }
}

/// Someone with IPv6 has billions of addresses, which all start the same.
fn network_of(ip: IpAddr) -> IpAddr {
    match ip.to_canonical() {
        IpAddr::V6(ip) => IpAddr::V6((u128::from(ip) & !u128::from(u64::MAX)).into()),
        ip @ IpAddr::V4(_) => ip,
    }
}
