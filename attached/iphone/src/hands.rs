//! A mouse and a keyboard, as fingers and keys of the device.

use crate::{
    Problem,
    device::{self, Open},
    picture::Wanted,
};
use idevice::{
    ReadWrite, RsdService,
    core_device::{
        ButtonState, IndigoHidClient, TouchscreenContact, UniversalHidServiceClient,
        build_multitouch_report,
    },
};
use std::{collections::VecDeque, time::Duration};
use tokio::{
    io::{AsyncBufReadExt, BufReader},
    sync::{mpsc, watch},
    time::{Instant, sleep, sleep_until},
};

type Stream = Box<dyn ReadWrite>;

const DIGITIZER: u64 = 0x0D;
const TOUCH_SCREEN: u64 = 0x04;
const CONSUMER: u64 = 0x0C;
const HOME: u64 = 0x40;
const SHIFT: u64 = 0xE1;
const WHOLE: f64 = 65535.0; // The far edge, in 16 bits.
/// As long as a person holds it. Shorter ones can be missed.
const PRESS: Duration = Duration::from_millis(90);
/// Two presses this close after each other show all apps.
const BETWEEN_PRESSES: Duration = Duration::from_millis(65);
/// After the last turn of the wheel. The finger rests for that time, so that the page stops there.
const LIFT_AFTER: Duration = Duration::from_millis(120);
/// Scrolling goes on with a new finger before it reaches the edge, where swipes mean something else.
const EDGE: f64 = 0.12;

#[derive(Clone, Copy, Debug, PartialEq)]
struct Place {
    x: f64,
    y: f64,
}

impl Place {
    fn is_near_edge(self) -> bool {
        let inside = EDGE..=1.0 - EDGE;
        !inside.contains(&self.x) || !inside.contains(&self.y)
    }

    /// As near as scrolling can start.
    fn inside(self) -> Self {
        Self {
            x: self.x.clamp(EDGE, 1.0 - EDGE),
            y: self.y.clamp(EDGE, 1.0 - EDGE),
        }
    }
}

#[derive(Debug, PartialEq)]
enum Command {
    Move(Place),
    Press(bool),
    /// In parts of the screen. The page goes that way, so the finger goes the other one.
    Scroll(Place),
    Pinch(f64),
    Key(u64, bool),
    Write(String),
    Home,
    Apps,
    Show(bool),
    Whole,
}

fn read(line: &str) -> Option<Command> {
    let (name, rest) = line.split_once(' ').unwrap_or((line, ""));
    let place = || {
        let (x, y) = rest.split_once(' ')?;
        let (x, y): (f64, f64) = (x.parse().ok()?, y.parse().ok()?);
        (x.is_finite() && y.is_finite()).then_some(Place { x, y })
    };
    Some(match name {
        "move" => Command::Move(place()?),
        "press" => Command::Press(rest == "down"),
        "scroll" => Command::Scroll(place()?),
        "pinch" => Command::Pinch(rest.parse().ok().filter(|each: &f64| each.is_finite())?),
        "key" => {
            let (usage, way) = rest.split_once(' ')?;
            Command::Key(usage.parse().ok()?, way == "down")
        }
        "write" => Command::Write(unescape(rest)),
        "home" => Command::Home,
        "apps" => Command::Apps,
        "show" => Command::Show(rest == "on"),
        "whole" => Command::Whole,
        _ => return None,
    })
}

fn unescape(text: &str) -> String {
    let mut letters = text.chars();
    std::iter::from_fn(|| match letters.next()? {
        '\\' => letters
            .next()
            .map(|next| if next == 'n' { '\n' } else { next }),
        other => Some(other),
    })
    .collect()
}

/// The newest place is the only one that counts, and scrolling adds up. So nothing waits behind
/// moves that are over, when the device answers slowly.
fn add(line: &mut VecDeque<Command>, next: Command) {
    match (line.back_mut(), &next) {
        (Some(Command::Move(last)), Command::Move(place)) => *last = *place,
        (Some(Command::Scroll(last)), Command::Scroll(by)) => {
            last.x += by.x;
            last.y += by.y;
        }
        (Some(Command::Pinch(last)), Command::Pinch(by)) => {
            *last = (1.0 + *last) * (1.0 + by) - 1.0
        }
        _ => line.push_back(next),
    }
}

/// A key of a US keyboard, and whether Shift is held for it.
fn key(letter: char) -> Option<(u64, bool)> {
    const FIRST_LETTER: u64 = 0x04;
    const FIRST_OTHER: u64 = 0x1E;
    // In the order of the keys. Spaces are keys that write nothing, but for the one before the dash.
    const PLAIN: &str = "1234567890\n\0\0\t -=[]\\\0;'`,./";
    const SHIFTED: &str = "!@#$%^&*()\0\0\0\0\0_+{}|\0:\"~<>?";
    if letter.is_ascii_alphabetic() {
        let place = u64::from(letter.to_ascii_lowercase() as u8 - b'a');
        return Some((FIRST_LETTER + place, letter.is_ascii_uppercase()));
    }
    let find = |keys: &str| keys.find(letter).filter(|_| letter != '\0');
    let plain = find(PLAIN).map(|at| (FIRST_OTHER + at as u64, false));
    plain.or_else(|| find(SHIFTED).map(|at| (FIRST_OTHER + at as u64, true)))
}

pub struct Hands {
    touch: UniversalHidServiceClient<Stream>,
    surface: u64,
    keys: IndigoHidClient<Stream>,
    at: Place,
    fingers: Fingers,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Fingers {
    Up,
    Pressing,
    Scrolling {
        at: Place,
        lift: Instant,
    },
    /// Around where the mouse is, this far to each side.
    Pinching {
        apart: f64,
        lift: Instant,
    },
}

impl Hands {
    pub async fn connect(open: &mut Open) -> Result<Self, Problem> {
        if device::is_dark(&device::information(open, "getdisplayinfo").await?) {
            let mut keys =
                IndigoHidClient::connect_rsd(&mut open.tunnel, &mut open.services).await?;
            press_home(&mut keys).await?;
        }
        let mut touch =
            UniversalHidServiceClient::connect_rsd(&mut open.tunnel, &mut open.services).await?;
        let surfaces = touch.list_connected_services().await?;
        let surface = surfaces
            .iter()
            .find(|each| {
                each.primary_usage_page == Some(DIGITIZER)
                    && each.primary_usage == Some(TOUCH_SCREEN)
            })
            .ok_or("It has no touch screen.")?
            .service_id;
        Ok(Self {
            touch,
            surface,
            keys: IndigoHidClient::connect_rsd(&mut open.tunnel, &mut open.services).await?,
            at: Place { x: 0.5, y: 0.5 },
            fingers: Fingers::Up,
        })
    }

    /// Until the input ends.
    pub async fn work(mut self, ask: watch::Sender<Wanted>) -> Result<(), Problem> {
        let (give, mut take) = mpsc::unbounded_channel();
        tokio::spawn(async move {
            let mut lines = BufReader::new(tokio::io::stdin()).lines();
            while let Ok(Some(line)) = lines.next_line().await {
                let Some(command) = read(&line) else { continue };
                if give.send(command).is_err() {
                    return;
                }
            }
        });
        let mut line = VecDeque::new();
        let result = loop {
            while let Ok(command) = take.try_recv() {
                add(&mut line, command);
            }
            if let Some(command) = line.pop_front() {
                if let Err(problem) = self.act(command, &ask).await {
                    break Err(problem);
                }
                continue;
            }
            tokio::select! {
                command = take.recv() => match command {
                    Some(command) => add(&mut line, command),
                    None => break Ok(()),
                },
                () = lift_at(self.fingers) => {
                    if let Err(problem) = self.let_go().await {
                        break Err(problem);
                    }
                }
            }
        };
        self.let_go().await?;
        result
    }

    async fn act(&mut self, command: Command, ask: &watch::Sender<Wanted>) -> Result<(), Problem> {
        match command {
            Command::Move(place) => {
                self.at = Place {
                    x: place.x.clamp(0.0, 1.0),
                    y: place.y.clamp(0.0, 1.0),
                };
                if self.fingers == Fingers::Pressing {
                    self.put(true, &[self.at]).await?;
                }
            }
            Command::Press(true) => {
                self.let_go().await?;
                self.put(true, &[self.at]).await?;
                self.fingers = Fingers::Pressing;
            }
            Command::Press(false) => {
                if self.fingers == Fingers::Pressing {
                    self.let_go().await?;
                }
            }
            Command::Scroll(by) => self.scroll(by).await?,
            Command::Pinch(larger) => self.pinch(larger).await?,
            Command::Key(usage, down) => {
                let state = if down {
                    ButtonState::Down
                } else {
                    ButtonState::Up
                };
                self.keys.send_keyboard(usage, state).await?;
            }
            Command::Write(text) => self.write(&text).await?,
            Command::Home => press_home(&mut self.keys).await?,
            Command::Apps => {
                press_home(&mut self.keys).await?;
                sleep(BETWEEN_PRESSES).await;
                press_home(&mut self.keys).await?;
            }
            Command::Show(on) => ask.send_modify(|wanted| wanted.shows = on),
            Command::Whole => ask.send_modify(|wanted| wanted.whole += 1),
        }
        Ok(())
    }

    async fn scroll(&mut self, by: Place) -> Result<(), Problem> {
        let from = match self.fingers {
            Fingers::Pressing => return Ok(()),
            Fingers::Scrolling { at, .. } if !at.is_near_edge() => at,
            _ => {
                self.let_go().await?;
                let start = self.at.inside();
                self.put(true, &[start]).await?;
                start
            }
        };
        let at = Place {
            x: (from.x - by.x).clamp(0.0, 1.0),
            y: (from.y - by.y).clamp(0.0, 1.0),
        };
        self.put(true, &[at]).await?;
        self.fingers = Fingers::Scrolling {
            at,
            lift: Instant::now() + LIFT_AFTER,
        };
        Ok(())
    }

    async fn pinch(&mut self, larger: f64) -> Result<(), Problem> {
        const START: f64 = 0.15; // Leaves as much room for larger as for smaller.
        const CLOSEST: f64 = 0.03; // Two fingers next to each other.
        const WIDEST: f64 = 0.45; // Almost to both edges from the middle.
        let before = match self.fingers {
            Fingers::Pressing => return Ok(()),
            Fingers::Pinching { apart, .. } => apart,
            _ => {
                self.let_go().await?;
                self.put(true, &self.around(START)).await?;
                START
            }
        };
        let apart = (before * (1.0 + larger)).clamp(CLOSEST, WIDEST);
        self.put(true, &self.around(apart)).await?;
        self.fingers = Fingers::Pinching {
            apart,
            lift: Instant::now() + LIFT_AFTER,
        };
        Ok(())
    }

    fn around(&self, apart: f64) -> [Place; 2] {
        [-apart, apart].map(|side| Place {
            x: (self.at.x + side).clamp(0.0, 1.0),
            y: self.at.y,
        })
    }

    async fn let_go(&mut self) -> Result<(), Problem> {
        match std::mem::replace(&mut self.fingers, Fingers::Up) {
            Fingers::Up => Ok(()),
            Fingers::Pressing => self.put(false, &[self.at]).await,
            Fingers::Scrolling { at, .. } => self.put(false, &[at]).await,
            Fingers::Pinching { apart, .. } => self.put(false, &self.around(apart)).await,
        }
    }

    async fn put(&mut self, touching: bool, places: &[Place]) -> Result<(), Problem> {
        let contacts: Vec<_> = (0..)
            .zip(places)
            .map(|(identity, place)| TouchscreenContact {
                identity,
                touching,
                x: (place.x * WHOLE).round() as u16,
                y: (place.y * WHOLE).round() as u16,
            })
            .collect();
        let report = build_multitouch_report(&contacts, None)?;
        Ok(self.touch.send_report(self.surface, report).await?)
    }

    async fn write(&mut self, text: &str) -> Result<(), Problem> {
        for (usage, shift) in text.chars().filter_map(key) {
            if shift {
                self.keys.send_keyboard(SHIFT, ButtonState::Down).await?;
            }
            self.keys.send_keyboard(usage, ButtonState::Down).await?;
            self.keys.send_keyboard(usage, ButtonState::Up).await?;
            if shift {
                self.keys.send_keyboard(SHIFT, ButtonState::Up).await?;
            }
        }
        Ok(())
    }
}

async fn lift_at(fingers: Fingers) {
    match fingers {
        Fingers::Scrolling { lift, .. } | Fingers::Pinching { lift, .. } => sleep_until(lift).await,
        Fingers::Up | Fingers::Pressing => std::future::pending().await,
    }
}

async fn press_home(keys: &mut IndigoHidClient<Stream>) -> Result<(), Problem> {
    keys.send_button(CONSUMER, HOME, ButtonState::Down).await?;
    sleep(PRESS).await;
    Ok(keys.send_button(CONSUMER, HOME, ButtonState::Up).await?)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn all(lines: &[&str]) -> Vec<Command> {
        let mut line = VecDeque::new();
        for each in lines {
            add(&mut line, read(each).unwrap());
        }
        line.into()
    }

    #[test]
    fn only_the_newest_place_waits_but_clicks_keep_theirs() {
        let place = |x, y| Command::Move(Place { x, y });
        assert_eq!(
            all(&[
                "move 0.1 0.1",
                "move 0.2 0.3",
                "press down",
                "move 0.4 0.4",
                "press up"
            ]),
            [
                place(0.2, 0.3),
                Command::Press(true),
                place(0.4, 0.4),
                Command::Press(false)
            ]
        );
        assert_eq!(
            all(&["scroll 0 0.25", "scroll 0.5 0.25"]),
            [Command::Scroll(Place { x: 0.5, y: 0.5 })]
        );
    }

    #[test]
    fn ignores_what_it_does_not_understand() {
        for line in [
            "",
            "jump",
            "move",
            "move 1",
            "move a b",
            "move NaN 0",
            "pinch inf",
            "key 4",
        ] {
            assert_eq!(read(line), None, "{line}");
        }
    }

    #[test]
    fn text_can_have_lines_and_backslashes() {
        let text = |line| read(line) == Some(Command::Write("a\n\\n ".into()));
        assert!(text(r"write a\n\\n "));
    }

    #[test]
    fn letters_are_keys_of_a_us_keyboard() {
        let keys = [
            ('a', 0x04, false),
            ('Z', 0x1D, true),
            ('1', 0x1E, false),
            ('!', 0x1E, true),
            ('\n', 0x28, false),
            ('\t', 0x2B, false),
            (' ', 0x2C, false),
            ('`', 0x35, false),
            ('?', 0x38, true),
        ];
        for (letter, usage, shift) in keys {
            assert_eq!(key(letter), Some((usage, shift)), "{letter:?}");
        }
        assert_eq!(key('é'), None);
        assert_eq!(key('\0'), None);
    }
}
