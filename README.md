# kapc

Use one computer from another. See its screen, use your own keyboard and mouse on it, and share the clipboard, files and sound. It works between macOS, Windows and Linux, over your own network, with no account and no server in between.

The [message format](kapb) is done. The rest is not there yet.

## Build

You need CMake 3.25, Ninja and a C++20 compiler. On Linux also pkg-config and the development files of FFmpeg and Xrandr. Installing [ccache](https://ccache.dev) makes rebuilds faster.

```sh
cmake --workflow --preset test           # build and test
cmake --workflow --preset sanitize       # the same, checking memory and undefined behaviour
cmake --workflow --preset windows-cross  # build for Windows with Zig, test in Wine
cmake --build --preset debug --target format
```

Licensed under the [GNU AGPL 3.0](LICENSE).
