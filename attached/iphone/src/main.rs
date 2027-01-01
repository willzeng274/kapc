//! iPhones and iPads that this Mac can reach, by cable or Wi-Fi, for kapc.
//!
//! `watch` says which there are, whenever that changes. `use` shows one and does what stands on
//! its input. Both end with their input. What they say is in `attached/helper.hpp`.

mod device;
mod hands;
mod picture;

use tokio::io::{AsyncBufReadExt, BufReader};

pub type Problem = Box<dyn std::error::Error>;

#[tokio::main(flavor = "current_thread")]
async fn main() {
    let words: Vec<String> = std::env::args().skip(1).collect();
    let words: Vec<&str> = words.iter().map(String::as_str).collect();
    let result = match words[..] {
        ["watch"] => {
            tokio::select! {
                result = device::watch() => result,
                () = input_ends() => Ok(()),
            }
        }
        ["use", id] => use_one(id).await,
        _ => Err("kapc-iphone watch, or kapc-iphone use ID".into()),
    };
    if let Err(problem) = result {
        eprintln!("{problem}");
        std::process::exit(1);
    }
}

async fn input_ends() {
    let mut lines = BufReader::new(tokio::io::stdin()).lines();
    while let Ok(Some(_)) = lines.next_line().await {}
}

async fn use_one(id: &str) -> Result<(), Problem> {
    let mut open = device::open(id).await?;
    let hands = hands::Hands::connect(&mut open).await?;
    let (ask, asked) = tokio::sync::watch::channel(picture::Wanted::default());
    // An answer about a touch takes as long as some pictures, so neither waits for the other.
    tokio::select! {
        result = hands.work(ask) => result,
        result = picture::show(open, asked) => result,
    }
}
