//! The helper as a program of its own. See lib.rs.

use std::{fs::File, io, os::fd::AsFd};

fn main() {
    let words: Vec<String> = std::env::args().skip(1).collect();
    let open = || -> io::Result<(File, File)> {
        let input = io::stdin().as_fd().try_clone_to_owned()?;
        let output = io::stdout().as_fd().try_clone_to_owned()?;
        Ok((input.into(), output.into()))
    };
    let result = open()
        .map_err(Into::into)
        .and_then(|(input, output)| kapc_iphone::run(&words, input, output));
    if let Err(problem) = result {
        eprintln!("{problem}");
        std::process::exit(1);
    }
}
