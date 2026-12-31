//! A relay of your own, for everyone who knows its address.

use std::net::{IpAddr, Ipv6Addr, SocketAddr};
use std::process::ExitCode;
use std::str::FromStr;
use std::time::SystemTime;

use axum::Router;
use axum::extract::{ConnectInfo, Request};
use axum::http::HeaderValue;
use axum::response::{IntoResponse, Response};
use axum::routing::get;
use kapc_relay::{Limits, Relay};
use tokio::net::TcpListener;
use tokio::signal::unix::{SignalKind, signal};

const USAGE: &str =
    "kapc-relay passes packets between computers with kapc that cannot reach each other.

  --port 7072          where it listens
  --address ::         on which of the addresses of this computer
  --ip-header NAME     behind a proxy: the header in which that says who connects, for example
                       cf-connecting-ip. Only with a proxy, because anyone can write a header
  --near URL           where computers in the same network reach it too, for example
                       http://192.168.1.5:7072
  --computers 2000     that may be connected at once
  --per-address 20     of them from one IP address
  --tries 60           connections a minute from one IP address
  --speed 4000         kilobytes a second for each IP address
  --total-speed 10000  kilobytes a second for everyone together

In the settings of kapc, its address goes into Relay for invitations, on both computers.
";

struct Options {
    port: u16,
    address: IpAddr,
    ip_header: Option<String>,
    near: Option<HeaderValue>,
    limits: Limits,
}

fn read_options(mut words: impl Iterator<Item = String>) -> Result<Options, String> {
    fn number<T: FromStr>(name: &str, text: &str) -> Result<T, String> {
        text.parse().map_err(|_| format!("{name} cannot be {text}."))
    }
    let mut options = Options {
        port: 7072,
        address: Ipv6Addr::UNSPECIFIED.into(),
        ip_header: None,
        near: None,
        limits: Limits::default(),
    };
    while let Some(name) = words.next() {
        let text = words.next().ok_or_else(|| format!("{name} needs a value."))?;
        match name.as_str() {
            "--port" => options.port = number(&name, &text)?,
            "--address" => options.address = number(&name, &text)?,
            "--ip-header" => options.ip_header = Some(text),
            "--near" => options.near = Some(number(&name, &text)?),
            "--computers" => options.limits.computers = number(&name, &text)?,
            "--per-address" => options.limits.per_address = number(&name, &text)?,
            "--tries" => options.limits.tries = number(&name, &text)?,
            "--speed" => options.limits.speed = 1000.0 * number::<f64>(&name, &text)?,
            "--total-speed" => {
                options.limits.total_speed = 1000.0 * number::<f64>(&name, &text)?;
            }
            _ => return Err(format!("There is no option {name}.")),
        }
    }
    Ok(options)
}

/// Who connects. A proxy writes the header for everyone. So whoever comes from this computer
/// without it is a program here, and nobody counts that.
fn ip_of(request: &Request, header: Option<&str>) -> Option<IpAddr> {
    let from = request.extensions().get::<ConnectInfo<SocketAddr>>()?.0.ip().to_canonical();
    let Some(name) = header else {
        return Some(from);
    };
    match request.headers().get(name) {
        Some(written) => written.to_str().ok().and_then(|ip| ip.parse().ok()).or(Some(from)),
        None => (!from.is_loopback()).then_some(from),
    }
}

async fn answer(relay: std::sync::Arc<Relay>, header: Option<&str>, request: Request) -> Response {
    if !request.headers().contains_key("upgrade") {
        return "This is a relay for kapc. Write its address into the settings of kapc.\n"
            .into_response();
    }
    let ip = ip_of(&request, header);
    relay.join(request, ip).await
}

fn log(line: &str) {
    let seconds =
        SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map_or(0, |since| since.as_secs());
    println!("{seconds} {line}");
}

async fn run(options: Options) -> std::io::Result<()> {
    let listener = TcpListener::bind((options.address, options.port)).await?;
    log(&format!("listens on {}", listener.local_addr()?));
    let limits = options.limits;
    let mut relay = Relay::new(move || limits, log);
    if let Some(near) = options.near {
        relay = relay.also_at(near);
    }
    let header = options.ip_header;
    let router = Router::new().fallback(get(async move |request: Request| {
        answer(relay, header.as_deref(), request).await
    }));
    let mut ended = signal(SignalKind::terminate())?;
    tokio::select! {
        result = axum::serve(
            listener,
            router.into_make_service_with_connect_info::<SocketAddr>(),
        ) => result,
        _ = ended.recv() => Ok(()),
        _ = tokio::signal::ctrl_c() => Ok(()),
    }
}

#[tokio::main]
async fn main() -> ExitCode {
    let words: Vec<_> = std::env::args().skip(1).collect();
    if words.iter().any(|word| word == "--help") {
        print!("{USAGE}");
        return ExitCode::SUCCESS;
    }
    let options = match read_options(words.into_iter()) {
        Ok(options) => options,
        Err(problem) => {
            eprintln!("{problem}\n\n{USAGE}");
            return ExitCode::FAILURE;
        }
    };
    match run(options).await {
        Ok(()) => ExitCode::SUCCESS,
        Err(problem) => {
            eprintln!("The relay cannot run: {problem}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_visitor_is_who_the_proxy_says_and_only_programs_here_are_not_counted() {
        let ip = |from: &str, written: Option<&str>, header| {
            let mut request = Request::new(axum::body::Body::empty());
            request.extensions_mut().insert(ConnectInfo(SocketAddr::new(from.parse().unwrap(), 1)));
            if let Some(written) = written {
                request.headers_mut().insert("from", written.parse().unwrap());
            }
            ip_of(&request, header).map(|ip| ip.to_string())
        };
        let proxy = Some("from");
        assert_eq!(ip("127.0.0.1", Some("203.0.113.7"), proxy).as_deref(), Some("203.0.113.7"));
        assert_eq!(ip("127.0.0.1", Some("nonsense"), proxy).as_deref(), Some("127.0.0.1"));
        assert_eq!(ip("::ffff:127.0.0.1", None, proxy), None);
        assert_eq!(ip("192.0.2.1", None, proxy).as_deref(), Some("192.0.2.1"));
        // Without a proxy the header is only something that anyone can write.
        assert_eq!(ip("192.0.2.1", Some("203.0.113.7"), None).as_deref(), Some("192.0.2.1"));
        assert_eq!(ip("127.0.0.1", None, None).as_deref(), Some("127.0.0.1"));
    }
}
