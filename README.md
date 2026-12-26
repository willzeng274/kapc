# kapc

Use one computer from another. See its screen, use your own keyboard and mouse on it, and share the clipboard, files and sound. It works between macOS, Windows and Linux, over your own network, with no account and no server in between.

This repository is being built one piece at a time. Each piece is finished and tested before the next one starts.

1. **[kapb](kapb)**, the format of every message. Everything else sends messages, so it comes first.
2. **Connections**: pairing two computers, encryption, and moving between networks without dropping.
3. **Video transport**: packets, repairing losses, and choosing a bitrate. Built against a simulated network, so bad connections can be repeated exactly.
4. **Screens**: capturing, encoding, decoding and showing them on each system.
5. **Keyboard and mouse.**
6. **Clipboard, files and messages.**
7. **Sound**, in both directions.
8. **Displays**: switching between them, and a virtual one for a computer without a monitor.
9. **The app and its installers.**

## Build

You need CMake 3.25, Ninja and a C++20 compiler. Installing [ccache](https://ccache.dev) makes rebuilds faster.

```sh
cmake --workflow --preset test           # build and test
cmake --workflow --preset sanitize       # the same, checking memory and undefined behaviour
cmake --workflow --preset windows-cross  # build for Windows with Zig, test in Wine
cmake --build --preset debug --target format
```
