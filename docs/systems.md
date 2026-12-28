# macOS, Windows and Linux

## macOS

The settings of kapc show what the system still has to allow. macOS asks again after each update, unless kapc is [signed](building.md#signing).

A kapc from a release looks for newer versions once a day, and installs them while nobody uses the computer. That can be turned off in the settings.

## Windows

It asks to run as administrator, because it cannot use the windows of administrators otherwise. It has only been tested in Wine there, where the screen cannot be captured.

There is a button for newer versions in the settings.

## Linux

It works with X11 and Wayland. Wayland desktops ask once whether it may see the screen and use the mouse and keyboard. GNOME has a switch for the second, Allow Remote Interaction, which is off at first. On Wayland, letters that the keyboard does not have may be left out when a program writes text.

There is a button for newer versions in the settings.

## The journal

kapc and kaplet write to a file called `journal`, in `~/Library/Application Support/kapc` on macOS, `%APPDATA%\\kapc` on Windows and `~/.local/share/kapc` on Linux. `kapc-agent` has one in its folder. It says when computers connected, by which way, and what took long, and holds the last 40 MB at most. While someone uses a computer, there is a line for each second with how fast everything was, unless Detailed log is off in the settings. Nothing that someone wrote, copied, saw or ran is in it, and nothing is sent anywhere.

`tools/journals.py <host>` shows the ones of several computers next to each other, by time.
