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
    afc::{AfcClient, opcode::AfcFopenMode},
    house_arrest::HouseArrestClient,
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
    fmt, fs,
    io::Write,
    net::{IpAddr, SocketAddr},
    os::unix::fs::{DirBuilderExt, OpenOptionsExt},
    path::{Path, PathBuf},
    str::FromStr,
    time::Duration,
};
use tokio::{io::AsyncWriteExt, net::TcpStream};
use uuid::Uuid;

const LABEL: &str = "kapc";
/// Where iOS listens. It tells its own network so, and cannot tell others.
const PORT: u16 = 49152;
/// It answers in less than a second from the same home, and one that sleeps never does.
const PATIENCE: Duration = Duration::from_secs(5);
/// The software that carries the connections in the tunnel needs some room for what it adds.
const LARGEST_PART: usize = 8192;
const HEADERS: usize = 60;

/// How to get to all ports of a device.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Place {
    Address(IpAddr),
    /// A port that the app on the device opened here. It first wants to hear which one is meant.
    Way(SocketAddr),
}

impl FromStr for Place {
    type Err = std::net::AddrParseError;
    fn from_str(text: &str) -> Result<Self, Self::Err> {
        text.parse()
            .map(Self::Address)
            .or_else(|_| text.parse().map(Self::Way))
    }
}

impl fmt::Display for Place {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Address(address) => address.fmt(to),
            Self::Way(address) => address.fmt(to),
        }
    }
}

impl Place {
    async fn connect(self, port: u16) -> Result<TcpStream, Problem> {
        let stream = match self {
            Self::Address(address) => TcpStream::connect((address, port)).await?,
            Self::Way(address) => {
                let mut stream = TcpStream::connect(address).await?;
                stream.write_u16(port).await?;
                stream
            }
        };
        stream.set_nodelay(true)?; // A touch is small, and should not wait for more.
        Ok(stream)
    }
}

/// What this Mac remembers about one. Whoever has this can use the device.
pub struct Known {
    pub id: String,
    pub about: About,
    pub place: Option<Place>,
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

    fn to_plist(&self) -> Dictionary {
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
        all
    }

    pub fn save(&self, folder: &Path) -> Result<(), Problem> {
        let path = file(folder, &self.id);
        let all = self.to_plist();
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

/// For one that is here.
pub async fn meet(
    provider: &dyn IdeviceProvider,
    id: &str,
    about: About,
) -> Result<Known, Problem> {
    let mut pairing = RpPairingFile::generate(LABEL);
    // It would be the same for every Mac, and the device only keeps one for each.
    pairing.identifier = Uuid::new_v4().to_string().to_uppercase();
    let service = RemotePairingLockdownService::connect(provider).await?;
    let mut client = service.into_client(LABEL)?;
    let pin = || async { String::from("000000") }; // Only an Apple TV has one.
    tokio::time::timeout(PATIENCE, client.connect(&mut pairing, pin)).await??;
    Ok(Known {
        id: id.into(),
        about,
        place: None,
        pairing,
    })
}

/// The one that comes with Kap. Others that have the engine can be added here.
const APP: &str = "run.awz.kap";
/// Where it looks for a key, and says that it has one.
const SETUP: &str = "Library/Application Support/setup";

pub struct App(AfcClient);

impl App {
    /// Nothing if it has one, or is not there.
    pub async fn missing_key(provider: &dyn IdeviceProvider) -> Result<Option<Self>, Problem> {
        let house = HouseArrestClient::connect(provider).await?;
        let Ok(mut files) = house.vend_container(APP).await else {
            return Ok(None);
        };
        let there = files.list_dir(SETUP).await.unwrap_or_default();
        Ok((!there.iter().any(|each| each == "ready")).then_some(Self(files)))
    }

    pub async fn give(mut self, known: Known) -> Result<(), Problem> {
        let mut text = Vec::new();
        plist::to_writer_xml(&mut text, &known.to_plist())?;
        let folder = format!("{SETUP}/{}", known.id);
        _ = self.0.remove_all(&folder).await; // From the last time, if nobody took it.
        self.0.mk_dir(&folder).await?;
        let path = format!("{folder}/elsewhere.plist");
        let mut file = self.0.open(path, AfcFopenMode::WrOnly).await?;
        file.write_entire(&text).await?;
        file.close().await?;
        Ok(())
    }
}

type Client = RemotePairingClient<RpPairingSocket<TcpStream>>;

/// Fails if another device is there.
async fn greet(known: &Known, place: Place) -> Result<Client, Problem> {
    let stream = place.connect(PORT).await?;
    let mut client = Client::new(RpPairingSocket::new(stream), LABEL);
    client.attempt_pair_verify().await?;
    client.validate_pairing(&mut known.pairing.clone()).await?;
    Ok(client)
}

pub async fn is_at(known: &Known, place: Place) -> bool {
    let answer = tokio::time::timeout(PATIENCE, greet(known, place)).await;
    matches!(answer, Ok(Ok(_)))
}

pub async fn open(known: &Known) -> Result<Open, Problem> {
    let place = known.place.ok_or("It is not connected.")?;
    let mut client = tokio::time::timeout(PATIENCE, greet(known, place)).await??;
    let port = client.create_tcp_listener().await?;
    let stream = place.connect(port).await?;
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn knows_an_address_from_a_way() {
        for text in ["100.64.0.2", "fd7a::2"] {
            let place: Place = text.parse().unwrap();
            assert!(matches!(place, Place::Address(_)));
            assert_eq!(place.to_string(), text);
        }
        let way: Place = "127.0.0.1:4000".parse().unwrap();
        assert!(matches!(way, Place::Way(_)));
        assert_eq!(way.to_string(), "127.0.0.1:4000");
        assert!("somewhere".parse::<Place>().is_err());
    }
}
