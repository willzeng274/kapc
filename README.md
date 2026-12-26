# kapc

Use one computer from another. See its screen, use your own keyboard and mouse on it, and share the clipboard, files and sound. It works between macOS, Windows and Linux, over your own network, with no account and no server in between.

## Use

Open kapc on two computers that are on the same network. On one of them press Add device, then Pair next to the other one. Type the code that the other computer shows, and approve it there. Then press Control screen.

A computer that is somewhere else can be added by its name or address, for example one from a VPN. kapc needs UDP port 48650.

On macOS, the settings of kapc show what the system still has to allow. Control, Option, Command and Escape together give the keyboard back to the computer you sit at.

On Linux it needs X11. On Windows it has only been tested in Wine, where the screen cannot be captured.

## Build

You need CMake 3.25, Ninja, a C++20 compiler and [Qt](https://www.qt.io) 6.8 with Qt Quick and Qt Shader Tools. On Linux also pkg-config and the development files of FFmpeg, X11 with Xfixes, Xrandr, Xss and Xtst, and PulseAudio. Installing [ccache](https://ccache.dev) makes rebuilds faster.

```sh
cmake --workflow --preset test           # build and test
cmake --workflow --preset sanitize       # the same, checking memory and undefined behaviour
cmake --workflow --preset windows-cross  # build for Windows with Zig, test in Wine
cmake --build --preset debug --target format
```

To make something to install, a disk image, an archive or a Debian package:

```sh
cmake --preset release
cmake --build --preset release --target package
```

macOS asks again what kapc may do after each update, unless it is signed. For that, add `-DKAPC_SIGN_AS="Developer ID Application: ..."` to the first line.

Licensed under the [GNU AGPL 3.0](LICENSE).
