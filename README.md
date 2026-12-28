# kapc

Use one computer from another. See its screen, use your own keyboard and mouse on it, and share the clipboard, files and sound. It works between macOS, Windows and Linux, over your own network, with no account.

## Use

Open kapc on two computers that are on the same network. On one of them press Add device, then Pair next to the other one. Type the code that the other computer shows, and approve it there. Then press Control screen.

A computer that is somewhere else can be added by its name or address, for example one from a VPN. kapc needs UDP port 48650.

Two computers that cannot reach each other, because both are behind a router, can meet at a relay. An invitation from an agent has an address there, and kapc connects to `relay.awz.run` only for those. A relay passes packets on that it cannot read, because the two computers encrypt them for each other. It does see their IP addresses, and when and how much they talk. `KAPC_RELAY` names another one, such as your own from [AWZ](https://github.com/willzeng274/awz).

From there they look for a direct way, which is faster. Each asks public servers how it looks from outside (STUN) and its router for a port (PCP, NAT-PMP or UPnP), and tells the other one through the encrypted connection. Then both try all addresses at the same time. The first that answers is used, and the relay takes over again when it ends. This only happens while there is nothing but the relay. It works with most routers at home. Where one gives a new port for each destination, as in many companies and mobile networks, it needs the other side to open one, and otherwise the relay stays. `KAPC_STUN` names other servers.

On macOS, the settings of kapc show what the system still has to allow. While you use another computer, Control, Option, Command and Escape together give the keyboard back to the one you sit at.

Each device can be kept from the screen, the mouse and keyboard, or the clipboard in its settings. Running commands and sharing this computer are off until someone allows them.

Someone who has an invitation can paste it in place of an address, or open it as a link on macOS.

On Linux it works with X11 and Wayland. Wayland desktops ask once whether it may see the screen and use the mouse and keyboard. GNOME has a switch for the second, Allow Remote Interaction, which is off at first. On Wayland, letters that the keyboard does not have may be left out when a program writes text. On Windows it asks to run as administrator, because it cannot use the windows of administrators otherwise. It has only been tested in Wine there, where the screen cannot be captured.

### Without a window

`kaplet` lets others use a computer from a terminal, for example a server. It is an app of its own on macOS, and comes with kapc elsewhere.

```sh
kaplet                    # let paired computers use this one
kaplet pair <host>        # pair with another one first, with a code
kaplet invite             # make an invitation
kaplet join <invitation>  # pair with the one that made it, without a code
kaplet update             # get the newest version
```

An invitation works once and for an hour. A computer that comes with one may do nothing at first. kaplet asks in the terminal the first time that it wants to see the screen or use the mouse and keyboard, and only then asks the system, one thing at a time. Without a terminal, everything new is refused.

In kaplet and in kapc, Control, Option, Command and Escape together stop everyone who uses the computer, also commands and ports, until someone presses them again. That is Control, Alt, Windows and Escape elsewhere. Wayland does not pass them on.

kaplet and kapc are the same computer for others, with the same pairings, so only one of them can run at a time.

### When something goes wrong

kapc and kaplet write to a file called `journal`, in `~/Library/Application Support/kapc` on macOS, `%APPDATA%\\kapc` on Windows and `~/.local/share/kapc` on Linux. `kapc-agent` has one in its folder. It says when computers connected, by which way, and what took long, and holds the last 4 MB at most. Nothing that someone wrote, copied, saw or ran is in it, and nothing is sent anywhere.

### For agents

`kapc-agent` lets an AI agent see and use devices. It is an [MCP](https://modelcontextprotocol.io) server on its standard input and output.

```sh
kapc-agent <folder> --name "My agent" [--address <host>]
```

The folder keeps its key and its devices, so each folder is one agent. Devices on the same network find it, and the host is where others reach it, for example over a VPN, at UDP port 48651 unless `--port` says otherwise. Without one, they use the relay. Its tool `invite` gives an invitation, which kapc or `kaplet join` takes on the device. The person there is asked before the agent sees the screen, and again before it uses the mouse and keyboard.

With `use`, an agent gives several steps at once, such as a click, some text and enter, and gets one picture at the end, or a short answer if nothing changed. With `look` it can also see only a part of the screen. Both keep the number of tokens small that a model has to read.

With `read`, it gets what is in a window as text, with a number for each button, field and text, and later only what changed. `use` can then press a button or fill a field by its number, also in a window behind others and without moving the mouse. This comes from what the system tells screen readers: Accessibility on macOS, UI Automation on Windows and AT-SPI on Linux. Whoever may see the screen may read it, and whoever may use the mouse and keyboard may use it. What is in password fields is never sent. Apps with GTK 4 do not say which fields these are, so kapc does not send what is in any of their fields with one line.

An agent and a person can use the same computer at the same time. With a `window`, `look` gives a picture of only that window, and all steps of `use` only happen in it, also behind others. The person keeps their mouse, their keyboard and the window in front. A small pointer shows where the agent is, and the bar says in which app. Once the person clicks or types in that window, the agent stops and is told so. It goes on when the person gives it back, was away from there for a minute, or tells the agent to. Without a window, the agent uses the mouse of the person, and stops as soon as the person moves it. Whoever watches from another device can take over and give back too.

With the step `open`, it starts an app or opens a page without anything coming to the front.

- **macOS:** This needs functions that Apple does not document, so an update can break it. Then the agent gets told to bring the window to the front. Drags in apps made with Chromium need that too.
- **Windows:** Keys together, such as Ctrl+C, only work in front.
- **Linux:** Only the desktop can give a program a mouse of its own. [Sway](https://swaywm.org) does, so there the agent uses the windows that are open. On GNOME, KDE and all others, `open` starts apps on a Sway that nobody sees, which has to be installed for that. Of the windows that the person opened there, only elements can be used behind others.


Steps can wait for something, such as a button with a name, or a change in a part of the picture. The device looks for it by itself, so nothing comes too late because of the network or because a model thinks. Text can name the field that it is for. The device then checks that this field has the keyboard, and stops and says what has it if another window took it.

For passwords there is a step `secret`, in which a model only gives a name. `kapc-agent` gets the password from a command that its owner sets, such as `--secrets "op read"`. It only goes into password fields, and never into an answer, an error or the journal. While someone could read it on the screen, there are no pictures. `--anywhere <name>` lets one with that name go into other fields too.

Its tool `devices` tells at once which devices are online, or when they last were, with their address, delay, system, battery, whether they are locked, and what they allow. A device that sleeps or loses its network counts as offline after 15 seconds.

With `run`, an agent runs a command in the shell of whoever is signed in there, for example the tests of a project. Someone there reads the first command and allows it, and can take that back in the settings. Commands go on while the connection is lost, and none starts twice. They never run as root or as administrator, and end with kapc or with the keys that stop everyone. What a command leaves running in the background ends with it.

With `open_port`, a port on the localhost of a device leads to the same port of the agent, for example to show a website that it runs, or for a sign-in in the browser there that comes back to `127.0.0.1`. Someone there allows each port once, and it closes when nobody uses it. Only programs on the two computers themselves reach it, and never anything else on their networks. It is off unless `kapc-agent` is started with `--ports any`. Where several people share the computer of the agent, `--ports given` leaves the choice to the program that passes its calls on.

With `share`, an agent brings the agent of someone else to a device. Someone there has to allow sharing once. The other agent can never do more than the one that brought it, loses what is taken from that one, may end after some hours, and goes when that one is removed.

## Build

You need CMake 3.25, Ninja, a C++20 compiler and [Qt](https://www.qt.io) 6.8 with Qt Quick and Qt Shader Tools. On Linux also pkg-config and the development files of AT-SPI, curl, FFmpeg, Wayland, X11 with Xfixes, Xrandr, Xss and Xtst, PipeWire, PulseAudio and libsystemd. Installing [ccache](https://ccache.dev) makes rebuilds faster.

```sh
cmake --workflow --preset test           # build and test
cmake --workflow --preset sanitize       # the same, checking memory and undefined behaviour
cmake --workflow --preset sanitize-threads  # the same, checking that threads do not disturb each other
cmake --workflow --preset windows-cross  # build for Windows with Zig, test in Wine
cmake --build --preset debug --target format tidy  # with clang-format and clang-tidy
```

To make something to install, a disk image, an archive or a Debian package:

```sh
cmake --preset release
cmake --build --preset release --target package
cmake --build --preset release --target package-kaplet  # kaplet alone, on macOS
```

`tools/release.py --publish` makes the version in `CMakeLists.txt` available to others, for macOS, Windows and Debian. Its first lines say what it needs. A kapc from there looks for newer versions once a day on macOS, and installs them while nobody uses the computer. That can be turned off in the settings. On Windows and Linux there is a button for it in the settings.

macOS asks again what kapc may do after each update, unless it is signed. For that, add `-DKAPC_SIGN_AS="Developer ID Application: ..."` to the first line.

Licensed under the [GNU AGPL 3.0](LICENSE).
