//! Devices that are somewhere else, for example in a VPN.
//!
//! macOS only finds them by cable or on its own network, and the service for that turns everyone
//! else away. The one that Apple's tools use without a cable answers from everywhere, to a Mac that
//! it knows. The two get to know each other while the device is here, and nobody is asked, because
//! it trusts this Mac already.

use crate::{
    Problem,
    device::{About, Open},
};
use idevice::{
    IdeviceService,
    provider::{IdeviceProvider, RsdProvider},
    remote_pairing::{
        RemotePairingClient, RemotePairingLockdownService, RpPairingFile, RpPairingSocket,
        connect_tls_psk_tunnel_native,
    },
    rsd::RsdHandshake,
    tcp::adapter::Adapter,
};
use plist::{Dictionary, Value};
use std::{
    fs,
    io::Write,
    net::IpAddr,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt},
    path::{Path, PathBuf},
    time::Duration,
};
use tokio::net::TcpStream;
use uuid::Uuid;

const LABEL: &str = "kapc";
/// Where iOS listens. It tells its own network so, and cannot tell others.
const PORT: u16 = 49152;
/// It answers in less than a second from the same home, and one that sleeps never does.
const PATIENCE: Duration = Duration::from_secs(5);
/// The software that carries the connections in the tunnel needs some room for what it adds.
const LARGEST_PART: usize = 8192;
const HEADERS: usize = 60;

/// What this Mac remembers about one. Whoever has this can use the device.
pub struct Known {
    pub id: String,
    pub about: About,
    pub place: Option<IpAddr>,
    pairing: RpPairingFile,
}

fn file(folder: &Path, id: &str) -> PathBuf {
    folder.join(id).join("elsewhere.plist")
}

impl Known {
    pub fn load(folder: &Path, id: &str) -> Option<Self> {
        let all: Dictionary = plist::from_file(file(folder, id)).ok()?;
        let text = |key| Some(all.get(key)?.as_string()?.to_owned());
        let number = |key| all.get(key)?.as_unsigned_integer();
        Some(Self {
            id: id.into(),
            about: About {
                name: text("name")?,
                system: text("system")?,
                wide: number("wide")?,
                high: number("high")?,
                scale: number("scale")?,
            },
            place: text("place").and_then(|place| place.parse().ok()),
            pairing: RpPairingFile::from_bytes(all.get("pairing")?.as_data()?).ok()?,
        })
    }

    pub fn save(&self, folder: &Path) -> Result<(), Problem> {
        let mut all = Dictionary::new();
        all.insert("name".into(), self.about.name.clone().into());
        all.insert("system".into(), self.about.system.clone().into());
        all.insert("wide".into(), self.about.wide.into());
        all.insert("high".into(), self.about.high.into());
        all.insert("scale".into(), self.about.scale.into());
        all.insert("pairing".into(), Value::Data(self.pairing.to_bytes()));
        if let Some(place) = self.place {
            all.insert("place".into(), place.to_string().into());
        }
        let path = file(folder, &self.id);
        let parent = path.parent().ok_or("It has no folder.")?;
        fs::DirBuilder::new()
            .recursive(true)
            .mode(0o700)
            .create(parent)?;
        let next = path.with_extension("new");
        let mut out = fs::OpenOptions::new()
            .write(true)
            .create(true)
            .truncate(true)
            .mode(0o600)
            .open(&next)?;
        plist::to_writer_xml(&mut out, &all)?;
        out.flush()?;
        fs::rename(next, path)?;
        Ok(())
    }
}

pub fn all(folder: &Path) -> Vec<Known> {
    let Ok(entries) = fs::read_dir(folder) else {
        return Vec::new();
    };
    let ids = entries.filter_map(|each| each.ok()?.file_name().into_string().ok());
    ids.filter_map(|id| Known::load(folder, &id)).collect()
}

/// For one that is here. Nothing changes if the two know each other already.
pub async fn meet(
    provider: &dyn IdeviceProvider,
    id: &str,
    about: About,
    before: Option<Known>,
) -> Result<Known, Problem> {
    let (mut pairing, place) = before.map_or_else(
        || {
            let mut new = RpPairingFile::generate(LABEL);
            // It would be the same for every Mac, and the device only keeps one for each.
            new.identifier = Uuid::new_v4().to_string().to_uppercase();
            (new, None)
        },
        |known| (known.pairing, known.place),
    );
    let service = RemotePairingLockdownService::connect(provider).await?;
    let mut client = service.into_client(LABEL)?;
    let pin = || async { String::from("000000") }; // Only an Apple TV has one.
    tokio::time::timeout(PATIENCE, client.connect(&mut pairing, pin)).await??;
    Ok(Known {
        id: id.into(),
        about,
        place,
        pairing,
    })
}

type Client = RemotePairingClient<RpPairingSocket<TcpStream>>;

/// Fails if another device is there.
async fn greet(known: &Known, place: IpAddr) -> Result<Client, Problem> {
    let stream = TcpStream::connect((place, PORT)).await?;
    let mut client = Client::new(RpPairingSocket::new(stream), LABEL);
    client.attempt_pair_verify().await?;
    client.validate_pairing(&mut known.pairing.clone()).await?;
    Ok(client)
}

pub async fn is_at(known: &Known, place: IpAddr) -> bool {
    let answer = tokio::time::timeout(PATIENCE, greet(known, place)).await;
    matches!(answer, Ok(Ok(_)))
}

pub async fn open(known: &Known) -> Result<Open, Problem> {
    let place = known.place.ok_or("It is not connected.")?;
    let mut client = tokio::time::timeout(PATIENCE, greet(known, place)).await??;
    let port = client.create_tcp_listener().await?;
    let stream = TcpStream::connect((place, port)).await?;
    stream.set_nodelay(true)?; // A touch is small, and should not wait for more.
    let tunnel = connect_tls_psk_tunnel_native(stream, client.encryption_key()).await?;
    let about = &tunnel.info;
    let (ours, theirs) = (about.client_address.parse()?, about.server_address.parse()?);
    let (port, largest) = (about.server_rsd_port, usize::from(about.mtu));
    let mut adapter = Adapter::new(Box::new(tunnel.into_inner()), ours, theirs);
    adapter.set_mss(largest.min(LARGEST_PART) - HEADERS);
    let mut tunnel = adapter.to_async_handle();
    let services = RsdHandshake::new(tunnel.connect_to_service_port(port).await?).await?;
    Ok(Open { tunnel, services })
}
