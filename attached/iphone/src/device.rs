//! Which devices there are, and the way to one.

use crate::{
    Problem, elsewhere,
    elsewhere::{App, Known, Place},
};
use idevice::{
    IdeviceService,
    core_device::CoreDeviceServiceClient,
    core_device_proxy::CoreDeviceProxy,
    lockdown::LockdownClient,
    provider::{IdeviceProvider, RsdProvider},
    rsd::RsdHandshake,
    tcp::handle::AdapterHandle,
    usbmuxd::{Connection, UsbmuxdAddr, UsbmuxdDevice},
};
use std::{
    collections::BTreeMap,
    fs::File,
    io::Write,
    path::Path,
    time::{Duration, Instant},
};
use tokio::sync::watch::Receiver;

const LABEL: &str = "kapc";
const TOUCH: &str = "com.apple.coredevice.hid.universalhidservice";
/// Someone plugs it in and then looks for it on the screen.
const LOOK_EVERY: Duration = Duration::from_secs(1);
/// One that was locked, or is not set up, can change that at any time. Asking wakes its radio.
const ASK_AGAIN_AFTER: Duration = Duration::from_secs(20);
/// A phone that sleeps leaves Wi-Fi for some seconds, and is still there.
const GONE_AFTER: Duration = Duration::from_secs(30);
/// On busy Wi-Fi, the many small questions before the first answer were seen to take ten seconds.
const PATIENCE: Duration = Duration::from_secs(25);
/// One that is elsewhere and did not answer. Each try wakes it, and most are asleep.
const LOOK_ELSEWHERE_EVERY: Duration = Duration::from_secs(60);

pub struct Open {
    pub tunnel: AdapterHandle,
    pub services: RsdHandshake,
}

#[derive(Clone, PartialEq)]
pub struct About {
    pub name: String,
    pub system: String,
    pub wide: u64,
    pub high: u64,
    pub scale: u64,
}

struct Seen {
    by_cable: bool,
    at: Instant,
    asked: Option<Instant>,
    about: Option<About>,
}

fn by_cable(device: &UsbmuxdDevice) -> bool {
    device.connection_type == Connection::Usb
}

async fn devices() -> Result<(Vec<UsbmuxdDevice>, UsbmuxdAddr), Problem> {
    let address = UsbmuxdAddr::UnixSocket(UsbmuxdAddr::SOCKET_FILE.into());
    if cfg!(target_os = "ios") {
        return Ok((Vec::new(), address)); // Nothing is connected to a phone.
    }
    let devices = address.connect(1).await?.get_devices().await?;
    Ok((devices, address))
}

/// The cable is faster, so it is taken if there is one.
fn best<'a>(devices: &'a [UsbmuxdDevice], id: &str) -> Option<&'a UsbmuxdDevice> {
    devices
        .iter()
        .filter(|each| each.udid == id)
        .max_by_key(|each| by_cable(each))
}

pub async fn open(id: &str, folder: &Path) -> Result<Open, Problem> {
    let (devices, address) = devices().await?;
    if let Some(device) = best(&devices, id) {
        let provider = device.to_provider(address.clone(), LABEL);
        let open = tokio::time::timeout(PATIENCE, reach(&provider)).await??;
        // Only once someone uses it here, and not for every phone that is only charged.
        if Known::load(folder, id).is_none()
            && let Err(problem) = remember(device, address, folder).await
        {
            eprintln!("{id}, for elsewhere: {problem}");
        }
        return Ok(open);
    }
    let known = Known::load(folder, id).ok_or("It is not connected.")?;
    tokio::time::timeout(PATIENCE, elsewhere::open(&known)).await?
}

async fn remember(
    device: &UsbmuxdDevice,
    address: UsbmuxdAddr,
    folder: &Path,
) -> Result<(), Problem> {
    let about = ask(device, address.clone()).await?;
    let provider = device.to_provider(address, LABEL);
    elsewhere::meet(&provider, &device.udid, about)
        .await?
        .save(folder)
}

/// An app on it with kapc's engine can do all this by itself, with a key of its own.
pub async fn free(id: &str) -> Result<(), Problem> {
    let (devices, address) = devices().await?;
    let Some(device) = best(&devices, id) else {
        return Ok(());
    };
    let provider = device.to_provider(address.clone(), LABEL);
    let Some(app) = App::missing_key(&provider).await? else {
        return Ok(());
    };
    let about = ask(device, address).await?;
    app.give(elsewhere::meet(&provider, id, about).await?).await
}

async fn reach(provider: &dyn IdeviceProvider) -> Result<Open, Problem> {
    let proxy = CoreDeviceProxy::connect(provider).await?;
    let port = proxy.tunnel_info().server_rsd_port;
    let mut tunnel = proxy.create_software_tunnel()?.to_async_handle();
    let services = RsdHandshake::new(tunnel.connect_to_service_port(port).await?).await?;
    if !services.services.contains_key(TOUCH) {
        return Err("It is not set up for developers.".into());
    }
    Ok(Open { tunnel, services })
}

pub async fn information(open: &mut Open, feature: &str) -> Result<plist::Dictionary, Problem> {
    let port = open
        .services
        .services
        .get("com.apple.coredevice.deviceinfo")
        .ok_or("It says nothing about itself.")?
        .port;
    let mut service =
        CoreDeviceServiceClient::new(open.tunnel.connect_to_service_port(port).await?).await?;
    let answer = service
        .invoke_with_plist(
            &format!("com.apple.coredevice.feature.{feature}"),
            plist::Dictionary::new(),
        )
        .await?;
    Ok(answer.into_dictionary().ok_or("It did not answer.")?)
}

async fn ask(device: &UsbmuxdDevice, address: UsbmuxdAddr) -> Result<About, Problem> {
    let provider = device.to_provider(address, LABEL);
    let mut lockdown = LockdownClient::connect(&provider).await?;
    lockdown
        .start_session(&provider.get_pairing_file().await?)
        .await?;
    let name = lockdown.get_value(Some("DeviceName"), None).await?;
    let family = lockdown.get_value(Some("DeviceClass"), None).await?;
    let version = lockdown.get_value(Some("ProductVersion"), None).await?;
    let system = if family.as_string() == Some("iPad") {
        "iPadOS"
    } else {
        "iOS"
    };
    let mut open = reach(&provider).await?;
    let screen = information(&mut open, "getdisplayinfo").await?;
    let (wide, high, scale) = size(&screen).ok_or("It did not say how large its screen is.")?;
    Ok(About {
        system: format!("{system} {}", version.as_string().unwrap_or_default()),
        name: name
            .as_string()
            .unwrap_or("iPhone")
            .replace(['\t', '\n'], " "),
        wide,
        high,
        scale,
    })
}

/// The one that is built in. Another one can be a monitor or a car.
fn screen(information: &plist::Dictionary) -> Option<&plist::Dictionary> {
    let displays = information.get("displays")?.as_array()?;
    let mut displays = displays.iter().filter_map(plist::Value::as_dictionary);
    displays.find(|each| each.get("primary").and_then(plist::Value::as_boolean) == Some(true))
}

fn size(information: &plist::Dictionary) -> Option<(u64, u64, u64)> {
    let mode = screen(information)?.get("currentMode")?.as_dictionary()?;
    let size = mode.get("size")?.as_array()?;
    let pixels = |at: usize| size.get(at)?.as_real().map(|each| each as u64);
    let scale = mode.get("preferredUIScale")?.as_unsigned_integer()?;
    Some((pixels(0)?, pixels(1)?, scale))
}

pub fn is_dark(information: &plist::Dictionary) -> bool {
    let light = screen(information).and_then(|each| each.get("backlightState")?.as_string());
    light.is_some_and(|state| !state.starts_with("active"))
}

/// One that is not here.
struct Away {
    known: Known,
    is_there: bool,
    asked: Option<(Instant, Vec<Place>)>,
}

impl Away {
    fn new(known: Known) -> Self {
        Self {
            known,
            is_there: false,
            asked: None,
        }
    }

    /// Where it was the last time, if it is still online there, or wherever it answers.
    async fn look(&mut self, folder: &Path, places: &[Place]) {
        self.is_there &= self.known.place.is_some_and(|at| places.contains(&at));
        let waits = self.asked.as_ref().is_some_and(|(at, among)| {
            at.elapsed() < LOOK_ELSEWHERE_EVERY && among.as_slice() == places
        });
        if self.is_there || waits {
            return;
        }
        for &place in places {
            if elsewhere::is_at(&self.known, place).await {
                self.is_there = true;
                self.known.place = Some(place);
                if let Err(problem) = self.known.save(folder) {
                    eprintln!("{}: {problem}", self.known.id);
                }
                break;
            }
        }
        self.asked = Some((Instant::now(), places.to_vec()));
    }
}

fn line(id: &str, way: &str, about: &About) -> String {
    format!(
        "{id}\t{way}\t{}\t{}\t{}\t{}\t{}\n",
        about.wide, about.high, about.scale, about.system, about.name
    )
}

/// The places are addresses where devices of the same person are online.
pub async fn watch(
    folder: &Path,
    places: Receiver<Vec<Place>>,
    mut output: File,
) -> Result<(), Problem> {
    let mut all: BTreeMap<String, Seen> = BTreeMap::new();
    let mut away: BTreeMap<String, Away> = BTreeMap::new();
    for known in elsewhere::all(folder) {
        away.insert(known.id.clone(), Away::new(known));
    }
    let mut told = None;
    loop {
        let (found, address) = devices().await?;
        for device in &found {
            let cable = best(&found, &device.udid).is_some_and(by_cable);
            let seen = all.entry(device.udid.clone()).or_insert(Seen {
                by_cable: cable,
                at: Instant::now(),
                asked: None,
                about: None,
            });
            seen.by_cable = cable;
            seen.at = Instant::now();
        }
        all.retain(|id, seen| {
            let stays = seen.at.elapsed() < GONE_AFTER;
            if !stays && let Some(known) = Known::load(folder, id) {
                away.insert(id.clone(), Away::new(known));
            }
            stays
        });
        for (id, seen) in &mut all {
            let waits = seen.asked.is_some_and(|at| at.elapsed() < ASK_AGAIN_AFTER);
            if let (None, false, Some(device)) = (&seen.about, waits, best(&found, id)) {
                let answer = tokio::time::timeout(PATIENCE, ask(device, address.clone())).await;
                seen.asked = Some(Instant::now());
                match answer {
                    Ok(Ok(about)) => seen.about = Some(about),
                    Ok(Err(problem)) => eprintln!("{id}: {problem}"),
                    Err(_) => eprintln!("{id}: It did not answer in time."),
                }
            }
        }
        let mut list = String::new();
        for (id, seen) in &all {
            if let Some(about) = &seen.about {
                let way = if seen.by_cable { "cable" } else { "wifi" };
                list += &line(id, way, about);
            }
        }
        let now = places.borrow().clone();
        for (id, device) in &mut away {
            if all.contains_key(id) {
                device.is_there = false;
                device.asked = None; // Once it leaves, at once.
                continue;
            }
            device.look(folder, &now).await;
            if device.is_there {
                list += &line(id, "elsewhere", &device.known.about);
            }
        }
        if told.as_ref() != Some(&list) {
            writeln!(output, "{list}")?;
            told = Some(list);
        }
        tokio::time::sleep(LOOK_EVERY).await;
    }
}
