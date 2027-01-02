//! iPhones and iPads that this Mac can reach, by cable or Wi-Fi, for kapc.
//!
//! `watch` says which there are, whenever that changes. `use` shows one and does what stands on
//! its input. Both end with their input. What they say is in `attached/helper.hpp`.

mod device;
mod elsewhere;
mod hands;
mod picture;

use elsewhere::Place;
use std::path::Path;
use tokio::{
    io::{AsyncBufReadExt, BufReader},
    sync::watch::{Sender, channel},
};

pub type Problem = Box<dyn std::error::Error>;

#[tokio::main(flavor = "current_thread")]
async fn main() {
    let words: Vec<String> = std::env::args().skip(1).collect();
    let words: Vec<&str> = words.iter().map(String::as_str).collect();
    let result = match words[..] {
        ["watch", folder] => {
            let (tell, places) = channel(Vec::new());
            tokio::select! {
                result = device::watch(Path::new(folder), places) => result,
                () = read_places(tell) => Ok(()),
            }
        }
        ["use", id, folder] => use_one(id, Path::new(folder)).await,
        _ => Err("kapc-iphone watch FOLDER, or kapc-iphone use ID FOLDER".into()),
    };
    if let Err(problem) = result {
        eprintln!("{problem}");
        std::process::exit(1);
    }
}

/// Until the input ends.
async fn read_places(tell: Sender<Vec<Place>>) {
    let mut lines = BufReader::new(tokio::io::stdin()).lines();
    while let Ok(Some(line)) = lines.next_line().await {
        if let Some(places) = line.strip_prefix("places") {
            let places = places.split_whitespace();
            tell.send_replace(places.filter_map(|each| each.parse().ok()).collect());
        }
    }
}

async fn use_one(id: &str, folder: &Path) -> Result<(), Problem> {
    let mut open = device::open(id, folder).await?;
    let hands = hands::Hands::connect(&mut open).await?;
    let (ask, asked) = channel(picture::Wanted::default());
    // An answer about a touch takes as long as some pictures, so neither waits for the other.
    tokio::select! {
        result = hands.work(ask) => result,
        result = picture::show(open, asked) => result,
    }
}
