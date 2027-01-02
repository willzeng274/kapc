//! The screen of the device, as the video that it makes of it.

use crate::{Problem, device::Open};
use idevice::{ReadWrite, RsdService, core_device::*, tcp::handle::UdpSocketHandle};
use std::{
    fs::File,
    io::Write,
    time::{Duration, Instant},
};
use tokio::{
    sync::watch,
    time::{sleep, timeout},
};
use uuid::Uuid;

#[derive(Default)]
pub struct Wanted {
    pub shows: bool,
    /// Counts up whenever a picture is needed that stands on its own.
    pub whole: u32,
}

/// What the device expects from whoever watches, as Apple's own tools do it.
const TELL_ARRIVED_EVERY: Duration = Duration::from_millis(50);
const TELL_ALIVE_EVERY: Duration = Duration::from_millis(900);
/// Eight seconds after the last whole picture or change it sends no more, and does not start again
/// when something changes. Only a request for a whole one wakes it, which takes another second.
const KEEP_AWAKE_EVERY: Duration = Duration::from_secs(5);
/// If it stopped anyway, nobody should wait for longer.
const WAKE_AFTER: Duration = Duration::from_millis(300);
/// It slept, or the network was gone. Wi-Fi alone can pause for some seconds.
const START_AGAIN_AFTER: Duration = Duration::from_secs(8);
/// To start or to stop the video.
const PATIENCE: Duration = Duration::from_secs(8);
/// One that was asked for can get lost as well.
const ASK_AGAIN_AFTER: Duration = Duration::from_millis(500);
const LOOK_EVERY: Duration = Duration::from_millis(25);
const SENDS_FROM: u16 = 50001;
const VIDEO: u64 = 140; // The number of H.265 in Apple's own video calls.
const MAIN_SCREEN: i64 = 1;

type Display = DisplayServiceClient<Box<dyn ReadWrite>>;

/// Whenever it is wanted, until something fails.
pub async fn show(
    mut open: Open,
    mut wanted: watch::Receiver<Wanted>,
    mut output: File,
) -> Result<(), Problem> {
    loop {
        if wanted.wait_for(|each| each.shows).await.is_err() {
            return std::future::pending().await; // The other one ends this.
        }
        let source = Uuid::new_v4().as_u128() as u32;
        let (mut display, video) = timeout(PATIENCE, start(&mut open, source)).await??;
        let result = receive(&video, source, &mut wanted, &mut output).await;
        timeout(PATIENCE, display.stop_media_stream()).await??;
        result?;
    }
}

async fn start(open: &mut Open, source: u32) -> Result<(Display, UdpSocketHandle), Problem> {
    let mut display = Display::connect_rsd(&mut open.tunnel, &mut open.services).await?;
    let video = open.tunnel.bind_udp(0).await?;
    let support = display.get_media_support_info().await?;
    let framework = support
        .as_dictionary()
        .and_then(|each| each.get("avcFrameworkVersion")?.as_string())
        .ok_or("It cannot show its screen.")?;
    let call = CallInfoBlob {
        call_id: 0,
        client_version: 1,
        device_type: "Mac".into(),
        framework_version: framework.into(),
        os_version: String::new(),
        device_name: None,
        audio_device_uid: None,
    };
    let name = Uuid::new_v4().to_string().to_uppercase();
    let parameters = build_start_video_parameters(
        &open.tunnel.host_ip().to_string(),
        video.local_port(),
        &open.tunnel.peer_ip().to_string(),
        SENDS_FROM,
        build_screen_video_offer(&name, &call, source)?,
        VIDEO,
        MAIN_SCREEN,
        Uuid::new_v4(),
    );
    display.start_media_stream(parameters).await?;
    Ok((display, video))
}

/// How much of what was sent came here. The device makes the video as good as that allows.
#[derive(Default)]
struct Arrived {
    first: Option<u16>,
    newest: u32,
    lost: u32,
    report: Option<(SenderReport, Instant)>,
}

impl Arrived {
    fn add(&mut self, number: u16) {
        const HALF: u16 = 0x8000; // Further ahead than this is behind. The numbers start again.
        if self.first.is_none() {
            (self.first, self.newest) = (Some(number), u32::from(number));
            return;
        }
        let ahead = number.wrapping_sub(self.newest as u16);
        if (1..HALF).contains(&ahead) {
            self.newest = self.newest.wrapping_add(u32::from(ahead));
            self.lost = self.lost.saturating_add(u32::from(ahead - 1));
        }
    }

    fn since_first(&self) -> u16 {
        (self.newest as u16).wrapping_sub(self.first.unwrap_or_default())
    }

    fn block(&self, media: u32) -> ReportBlock {
        const PER_SECOND: f64 = 65536.0; // As reports of RTP count time.
        let mut block = ReportBlock {
            source_ssrc: media,
            highest_seq: self.newest,
            cumulative_lost: self.lost,
            ..Default::default()
        };
        if let Some((report, at)) = self.report.filter(|(report, _)| report.ssrc == media) {
            block.lsr = report.ntp_middle;
            block.dlsr = (at.elapsed().as_secs_f64() * PER_SECOND) as u32;
        }
        block
    }
}

async fn receive(
    video: &UdpSocketHandle,
    source: u32,
    wanted: &mut watch::Receiver<Wanted>,
    output: &mut File,
) -> Result<(), Problem> {
    let start = Instant::now();
    let mut codec = HevcDepacketizer::new();
    let mut arrived = Arrived::default();
    let (mut port, mut media, mut pictures) = (SENDS_FROM, None, 0u16);
    let (mut told_arrived, mut told_alive, mut heard) = (start, start, start);
    let (mut last_picture, mut last_whole) = (start, start);
    let mut whole_asked = wanted.borrow().whole;
    let (mut needs_whole, mut asked_at, mut asks) = (false, None::<Instant>, 0u8);
    let mut picture = Vec::new();
    loop {
        {
            let now = wanted.borrow();
            if !now.shows {
                return Ok(());
            }
            needs_whole |= std::mem::replace(&mut whole_asked, now.whole) != now.whole;
        }
        if heard.elapsed() > START_AGAIN_AFTER {
            return Ok(());
        }
        needs_whole |=
            last_picture.elapsed() > WAKE_AFTER || last_whole.elapsed() > KEEP_AWAKE_EVERY;
        if let Some(media) = media {
            if told_arrived.elapsed() >= TELL_ARRIVED_EVERY {
                told_arrived = Instant::now();
                let clock = start.elapsed().as_millis() as u16;
                let report = build_rctl(source, clock, pictures, arrived.since_first());
                video.send_to(port, report).await?;
            }
            if told_alive.elapsed() >= TELL_ALIVE_EVERY {
                told_alive = Instant::now();
                let report = build_liveness(source, "kapc", &[arrived.block(media)]);
                video.send_to(port, report).await?;
            }
            if needs_whole && asked_at.is_none_or(|at| at.elapsed() >= ASK_AGAIN_AFTER) {
                asked_at = Some(Instant::now());
                asks = asks.wrapping_add(1);
                let blocks = [arrived.block(media)];
                let ask = build_keyframe_request(source, "kapc", media, &blocks, asks);
                video.send_to(port, ask).await?;
            }
        }
        let packet = tokio::select! {
            packet = video.recv() => packet?,
            () = sleep(LOOK_EVERY) => continue,
        };
        if packet.source_port != 0 {
            port = packet.source_port;
        }
        if is_rtcp(&packet.data) {
            if let Some(report) = SenderReport::parse_first(&packet.data) {
                heard = Instant::now();
                arrived.report = Some((report, heard));
            }
            continue;
        }
        let Some(part) = RtpPacket::parse(&packet.data) else {
            continue;
        };
        media = Some(part.ssrc);
        heard = Instant::now();
        arrived.add(part.sequence_number);
        codec.push(part.sequence_number, part.timestamp, part.payload);
        picture.append(&mut codec.take_output());
        if !part.marker {
            continue;
        }
        let whole = give(&mut picture, output)?;
        if whole {
            (needs_whole, asked_at, last_whole) = (false, None, Instant::now());
        }
        last_picture = Instant::now();
        pictures = pictures.wrapping_add(1);
        let acknowledge = build_frame_ack(source, part.timestamp);
        video.send_to(port, acknowledge).await?;
    }
}

/// Whether it stands on its own. Each starts with its length and that.
fn give(picture: &mut Vec<u8>, output: &mut File) -> Result<bool, Problem> {
    // The device adds this to the last part of some pictures. Decoders do not know it.
    const AFTER: [u8; 14] = [4, 240, 10, 192, 0, 0, 3, 0, 0, 4, 236, 10, 176, 3];
    if picture.ends_with(&AFTER) {
        picture.truncate(picture.len() - AFTER.len());
    }
    if picture.is_empty() {
        return Ok(false);
    }
    let whole = is_whole(picture);
    output.write_all(&u32::try_from(picture.len())?.to_le_bytes())?;
    output.write_all(&[u8::from(whole)])?;
    output.write_all(picture)?;
    picture.clear();
    Ok(whole)
}

fn is_whole(picture: &[u8]) -> bool {
    const START: [u8; 3] = [0, 0, 1];
    // The kinds of parts in H.265 that do not need an earlier picture.
    const WHOLE: std::ops::RangeInclusive<u8> = 16..=21;
    picture
        .windows(START.len() + 1)
        .any(|part| part.starts_with(&START) && WHOLE.contains(&(part[START.len()] >> 1 & 0x3F)))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn counts_what_got_lost_over_the_end_of_the_numbers() {
        let mut arrived = Arrived::default();
        for number in [65534, 65535, 0, 0, 65535, 2] {
            arrived.add(number);
        }
        assert_eq!(arrived.since_first(), 4);
        assert_eq!(arrived.block(7).highest_seq, 65538);
        assert_eq!(arrived.block(7).cumulative_lost, 1);
    }

    #[test]
    fn knows_a_picture_that_stands_on_its_own() {
        assert!(is_whole(&[0, 0, 0, 1, 0x40, 1, 0, 0, 0, 1, 0x26, 1]));
        assert!(!is_whole(&[0, 0, 0, 1, 0x02, 1]));
    }
}
