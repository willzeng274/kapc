//! iPhones and iPads that this Mac can reach, by cable or Wi-Fi, for kapc. In an app on an iPhone,
//! that phone itself.
//!
//! `watch` says which there are, whenever that changes. `use` shows one and does what stands on
//! its input. Both end with their input. What they say is in `attached/helper.hpp`.

mod device;
mod elsewhere;
mod hands;
mod picture;

use elsewhere::Place;
use std::{
    ffi::{CStr, c_char, c_int},
    fs::File,
    io::{BufRead, BufReader},
    os::fd::{FromRawFd, OwnedFd},
    path::Path,
};
use tokio::sync::{
    mpsc::{self, UnboundedReceiver},
    watch::{Sender, channel},
};

pub type Problem = Box<dyn std::error::Error>;
type Lines = UnboundedReceiver<String>;

/// Until the input ends, or something fails.
pub fn run(words: &[String], input: File, output: File) -> Result<(), Problem> {
    let words: Vec<&str> = words.iter().map(String::as_str).collect();
    let runtime = tokio::runtime::Builder::new_current_thread()
        .enable_all()
        .build()?;
    let lines = read(input);
    runtime.block_on(async {
        match words[..] {
            ["watch", folder] => {
                let (tell, places) = channel(Vec::new());
                tokio::select! {
                    result = device::watch(Path::new(folder), places, output) => result,
                    () = read_places(lines, tell) => Ok(()),
                }
            }
            ["use", id, folder] => use_one(id, Path::new(folder), lines, output).await,
            _ => Err("kapc-iphone watch FOLDER, or kapc-iphone use ID FOLDER".into()),
        }
    })
}

/// The same for a program that cannot start others, such as an app on a phone. Takes both files, and
/// comes back when it is over.
///
/// # Safety
/// There have to be so many words, which end with a zero, and nobody else may close the files.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kapc_iphone_run(
    words: *const *const c_char,
    count: usize,
    input: c_int,
    output: c_int,
) {
    let (words, input, output) = unsafe {
        let words = std::slice::from_raw_parts(words, count);
        let words: Vec<String> = words
            .iter()
            .map(|&word| CStr::from_ptr(word).to_string_lossy().into_owned())
            .collect();
        (
            words,
            OwnedFd::from_raw_fd(input),
            OwnedFd::from_raw_fd(output),
        )
    };
    // As much as a program has on a Mac. Other threads in an app have less than this needs.
    const STACK: usize = 8 << 20;
    let work = move || {
        if let Err(problem) = run(&words, input.into(), output.into()) {
            eprintln!("{problem}");
        }
    };
    if let Ok(thread) = std::thread::Builder::new().stack_size(STACK).spawn(work) {
        _ = thread.join();
    }
}

/// Reading a file waits, so it has a thread of its own.
fn read(input: File) -> Lines {
    let (give, take) = mpsc::unbounded_channel();
    std::thread::spawn(move || {
        for line in BufReader::new(input).lines().map_while(Result::ok) {
            if give.send(line).is_err() {
                return;
            }
        }
    });
    take
}

async fn read_places(mut lines: Lines, tell: Sender<Vec<Place>>) {
    while let Some(line) = lines.recv().await {
        if let Some(places) = line.strip_prefix("places") {
            let places = places.split_whitespace();
            tell.send_replace(places.filter_map(|each| each.parse().ok()).collect());
        }
    }
}

async fn use_one(id: &str, folder: &Path, lines: Lines, output: File) -> Result<(), Problem> {
    let mut open = device::open(id, folder).await?;
    let hands = hands::Hands::connect(&mut open).await?;
    let (ask, asked) = channel(picture::Wanted::default());
    let free = async {
        if let Err(problem) = device::free(id).await {
            eprintln!("{id}, for itself: {problem}");
        }
        std::future::pending().await // The others go on.
    };
    // An answer about a touch takes as long as some pictures, so neither waits for the other.
    tokio::select! {
        () = free => Ok(()),
        result = hands.work(lines, ask) => result,
        result = picture::show(open, asked, output) => result,
    }
}
