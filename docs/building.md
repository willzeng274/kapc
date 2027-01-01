# Building

You need CMake 3.25, Ninja, a C++20 compiler and [Qt](https://www.qt.io) 6.8 with Qt Quick and Qt Shader Tools. On Linux also pkg-config and the development files of AT-SPI, curl, FFmpeg, Wayland, X11 with Xfixes, Xrandr, Xss and Xtst, PipeWire, PulseAudio and libsystemd. On macOS, `brew install rust` adds the part for [iPhones](systems.md#iphones). Installing [ccache](https://ccache.dev) makes rebuilds faster.

```sh
cmake --workflow --preset test           # build and test
cmake --workflow --preset sanitize       # the same, checking memory and undefined behaviour
cmake --workflow --preset sanitize-threads  # the same, checking that threads do not disturb each other
cmake --workflow --preset windows-cross  # build for Windows with Zig, test in Wine
cmake --build --preset debug --target format tidy  # with clang-format and clang-tidy
```

## Testing networks

The tests have a network of their own, on which hours pass in seconds. `tools/networks.py` tries the real programs on real routers. On one Linux computer it makes two homes and an internet, and connects two computers in 22 situations, such as strict routers, no UDP, poor Wi-Fi, a move to another network, or a router that restarts. It says how long a picture took and by which way it came.

`tools/streaming.py` tests how good that is to use. In the same homes, Linux makes the network slow, late and lossy, or someone uploads a file next to it. Text scrolls on one computer while the other moves its mouse and types there. It says how many pictures arrive, how old and how sharp they are, how long input takes, and whether every key and move arrived in order. Real Wi-Fi is not part of it, and `tools/networks.Dockerfile` runs both on any computer with Docker. `net/tests/rate_test.cpp` has delays that were measured on one.

## Numbers

Every fixed number says next to it why it is what it is, or its name does. `tools/constants.py check` lists the ones that do not.

`tools/constants.py try net/rate.cpp` finds out what the numbers in a file are good for. It halves and doubles each one, and runs a benchmark on networks that are not real, or `video/bench/sender.cpp` with the real encoder. It says what gets better or worse by more than chance. The results are in `net/bench/results.md` and `video/bench/results.md`.

## Packages

To make something to install, a disk image, an archive or a Debian package:

```sh
cmake --preset release
cmake --build --preset release --target package
cmake --build --preset release --target package-kaplet  # kaplet alone, on macOS
```

## Signing

macOS asks again what kapc may do after each update, unless it is signed. For that, add `-DKAPC_SIGN_AS="Developer ID Application: ..."` to the first line.

## Releases

`tools/release.py --publish notes.md` publishes the version in `CMakeLists.txt` for macOS, Windows and Debian. The file has the list of changes in Markdown, and the script adds the installation steps. With `--beta` it gets a number that is higher each time. Its first lines say what it needs.

kapc looks for a new version every hour, and only takes what is signed with our key. It starts the new one when someone presses **Restart to update**, or with its next start. `kaplet` has no window, so it starts again by itself while nobody uses that computer. On Debian `kapc-update.timer` puts new versions in place, and `sudo systemctl disable --now kapc-update.timer` ends that.
