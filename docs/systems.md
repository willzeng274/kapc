# macOS, Windows and Linux

## Everywhere

kapc gets newer versions by itself, and starts them when someone presses **Restart to update**, or with its next start.

While you use another computer, all keys go there, also the Windows key, Command and Tab, or Alt and Tab. They are passed on by where they are on the keyboard, so the layout of the other computer decides which letter comes out. Caps Lock and Num Lock are set as they are on yours when you begin. The mouse has five buttons and a wheel in both directions. Gamepads, pens and touch are not passed on.

## macOS

The settings of kapc show what the system still has to allow. macOS asks again after each update, unless kapc is [signed](building.md#signing).

## Windows

It asks to run as administrator, because it cannot use the windows of administrators otherwise. It has only been tested in Wine there, where the screen cannot be captured.

## Linux

It works with X11 and Wayland. Wayland desktops ask once whether it may see the screen and use the mouse and keyboard. GNOME has a switch for the second, Allow Remote Interaction, which is off at first. Your desktop decides whether a program may have keys such as Super. GNOME asks you once, and kapc says so if yours cannot do it. With X11, scrolling goes by whole steps of a wheel, and with Wayland as smoothly as on your trackpad. On Wayland, Caps Lock there stays as it was, because no desktop says how it is, and letters that the keyboard does not have may be left out when a program writes text.

## The journal

kapc and kaplet write to a file called `journal`, in `~/Library/Application Support/kapc` on macOS, `%APPDATA%\\kapc` on Windows and `~/.local/share/kapc` on Linux. `kapc-agent` has one in its folder. It says when computers connected, by which way, and what took long, and holds the last 40 MB at most. While someone uses a computer, there is a line for each second with how fast everything was, unless Detailed log is off in the settings. Nothing that someone wrote, copied, saw or ran is in it, and nothing is sent anywhere.

`tools/journals.py <host>` shows the ones of several computers next to each other, by time.
