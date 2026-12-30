# Agents

`kapc-agent` lets an AI agent see and use devices. It is an [MCP](https://modelcontextprotocol.io) server on its standard input and output.

```sh
kapc-agent <folder> --name "My agent" [--address <host>]
```

The folder keeps its key and its devices, so each folder is one agent. Devices on the same network find it, and the host is where others reach it, for example over a VPN, at UDP port 48651 unless `--port` says otherwise. Without one, they use the relay. Its tool `invite` gives an invitation, which kapc or `kaplet join` takes on the device. The person there is asked before the agent sees the screen, and again before it uses the mouse and keyboard.

## Which devices there are

Its tool `devices` tells at once which devices are online, or when they last were, with their address, delay, system, battery, whether they are locked, and what they allow. A device that sleeps or loses its network counts as offline after 15 seconds.

## Seeing and using

With `use`, an agent gives several steps at once, such as a click, some text and enter, and gets one picture at the end, or a short answer if nothing changed. With `look` it can also see only a part of the screen. Both keep the number of tokens small that a model has to read.

With `read`, it gets what is in a window as text, with a number for each button, field and text, and later only what changed. `use` can then press a button or fill a field by its number, also in a window behind others and without moving the mouse. This comes from what the system tells screen readers: Accessibility on macOS, UI Automation on Windows and AT-SPI on Linux. Whoever may see the screen may read it, and whoever may use the mouse and keyboard may use it. What is in password fields is never sent. Apps with GTK 4 do not say which fields these are, so kapc does not send what is in any of their fields with one line.

Steps can wait for something, such as a button with a name, or a change in a part of the picture. The device looks for it by itself, so nothing comes too late because of the network or because a model thinks. Text can name the field that it is for. The device then checks that this field has the keyboard, and stops and says what has it if another window took it.

## Next to a person

An agent and a person can use the same computer at the same time. With a `window`, `look` gives a picture of only that window, and all steps of `use` only happen in it, also behind others. The person keeps their mouse, their keyboard and the window in front. A small pointer shows where the agent is, and the bar says in which app. Once the person clicks or types in that window, the agent stops and is told so. It goes on when the person gives it back, was away from there for a minute, or tells the agent to. Without a window, the agent uses the mouse of the person, and stops as soon as the person moves it. Whoever watches from another device can take over and give back too.

With the step `open`, it starts an app or opens a page without anything coming to the front.

- **macOS:** This needs functions that Apple does not document, so an update can break it. Then the agent gets told to bring the window to the front. Drags in apps made with Chromium, and in lists made with AppKit, need that too. Choosing from a drop-down takes the keyboard for a moment, about 0.02 seconds.
- **Hovering:** `move` with a window shows what only shows under the mouse, such as a menu of a page. On macOS, only Chrome and other apps made with Chromium take that. Others only see the real mouse.
- **Windows:** Keys together, such as Ctrl+C, only work in front.
- **Linux:** Only the desktop can give a program a mouse of its own. [Sway](https://swaywm.org) does, so there the agent uses the windows that are open. On GNOME, KDE and all others, `open` starts apps on a Sway that nobody sees, which has to be installed for that. Of the windows that the person opened there, only elements can be used behind others.

## Passwords

For passwords there is a step `secret`, in which a model only gives a name. `kapc-agent` gets the password from a command that its owner sets, such as `--secrets "op read"`. It only goes into password fields, and never into an answer, an error or the journal. While someone could read it on the screen, there are no pictures. `--anywhere <name>` lets one with that name go into other fields too.

## Commands

With `run`, an agent runs a command in the shell of whoever is signed in there, for example the tests of a project. Someone there reads the first command and allows it, and can take that back in the settings. Commands go on while the connection is lost, and none starts twice. They never run as root or as administrator, and end with kapc or when someone presses **Stop everyone**. What a command leaves running in the background ends with it.

## Ports

With `open_port`, a port on the localhost of a device leads to the same port of the agent, for example to show a website that it runs, or for a sign-in in the browser there that comes back to `127.0.0.1`. Someone there allows each port once, and it closes when nobody uses it. Only programs on the two computers themselves reach it, and never anything else on their networks. It is off unless `kapc-agent` is started with `--ports any`. Where several people share the computer of the agent, `--ports given` leaves the choice to the program that passes its calls on.

## Sharing a device

With `share`, an agent brings the agent of someone else to a device. Someone there has to allow sharing once. The other agent can never do more than the one that brought it, loses what is taken from that one, may end after some hours, and goes when that one is removed.
