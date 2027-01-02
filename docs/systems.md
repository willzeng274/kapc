# macOS, Windows and Linux

## Everywhere

kapc gets newer versions by itself, and starts them when someone presses **Restart to update**, or with its next start.

While you use another computer, all keys go there, also the Windows key, Command and Tab, or Alt and Tab. They are passed on by where they are on the keyboard, so the layout of the other computer decides which letter comes out. Caps Lock and Num Lock are set as they are on yours when you begin. The mouse has five buttons and a wheel in both directions. Gamepads, pens and touch are not passed on.

## macOS

The settings of kapc show what the system still has to allow. macOS asks again after each update, unless kapc is [signed](building.md#signing).

## iPhones

A Mac can share the iPhones and iPads that it reaches. Each is then a device of its own in kapc, for everyone who may use that Mac without asking, and from wherever they can reach the Mac. The mouse is a finger, the wheel scrolls, and the keyboard is one that is plugged in. The bar has buttons for the home screen and for what is open, which are also Command and H, and Command and Tab. Nothing is installed on the phone.

1. Connect the phone to the Mac with a cable, and tap **Trust** on it.
2. Turn on **Settings > Privacy & Security > Developer Mode** there, and open Xcode once with the phone connected. It needs iOS 27, and an Xcode that knows the phone.
3. Turn on **Share connected phones** in the settings of kapc on the Mac.

It works without a cable on the same Wi-Fi once wireless debugging is on, and takes the cable when there is one, which is faster. If two Macs reach the same phone, the one with the cable shares it. iOS shows that its screen is shared. A phone that is locked has to be unlocked with its passcode, and one that is turned sideways is still shown upright. Writing only knows the letters of a US keyboard.

You can be anywhere, because the Mac passes the phone on by the same ways as its own screen, over the local network, a VPN, a direct way or the relay.

The phone can be somewhere else too. It has to be connected to the Mac once before, with **Share connected phones** on, and then there are two ways. Either it and the Mac both run [Tailscale](https://tailscale.com) with the same account. Or an app on it that has the engine of kapc opens a small VPN, which leads only computers that it knows to the phone, directly or through the relay. iOS allows one VPN at a time. kapc finds the phone by itself.

[iphone-use](https://github.com/willzeng274/iphone-use) controls an iPhone without kapc, from a small window on the Mac, by voice, or through tools that are made for agents. kapc reaches the phone in the same way, through the developer services of iOS.

For each kind of device there is a helper, a small program that kapc talks to over its pipes. [`helper.hpp`](../attached/helper.hpp) says how.

## Android

A Mac or a Linux computer shares Android phones and tablets in the same way.

1. Install Google's [platform tools](https://developer.android.com/tools/releases/platform-tools) on the computer, for example with `brew install android-platform-tools` or `apt install adb`.
2. On the phone, tap **Settings > About phone > Build number** seven times, and turn on **USB debugging** in the new **Developer options**.
3. Connect it with a cable, and allow the computer on the phone.
4. Turn on **Share connected phones** in the settings of kapc.

For Wi-Fi, turn on **Wireless debugging** there too, and pair once with `adb pair`. The screen and the touches go through the server of [scrcpy](https://github.com/Genymobile/scrcpy), which runs only while someone uses the phone and installs nothing. The keyboard is one that is plugged in, and letters that it does not have are pasted, which replaces what was copied on the phone. Escape goes back.

## Windows

It asks to run as administrator, because it cannot use the windows of administrators otherwise. It has only been tested in Wine there, where the screen cannot be captured.

## Linux

It works with X11 and Wayland. Wayland desktops ask once whether it may see the screen and use the mouse and keyboard. GNOME has a switch for the second, Allow Remote Interaction, which is off at first. Your desktop decides whether a program may have keys such as Super. GNOME asks you once, and kapc says so if yours cannot do it. With X11, scrolling goes by whole steps of a wheel, and with Wayland as smoothly as on your trackpad. On Wayland, Caps Lock there stays as it was, because no desktop says how it is, and letters that the keyboard does not have may be left out when a program writes text.

## The journal

kapc and kaplet write to a file called `journal`, in `~/Library/Application Support/kapc` on macOS, `%APPDATA%\\kapc` on Windows and `~/.local/share/kapc` on Linux. `kapc-agent` has one in its folder. It says when computers connected, by which way, and what took long, and holds the last 40 MB at most. While someone uses a computer, there is a line for each second with how fast everything was, unless Detailed log is off in the settings. Nothing that someone wrote, copied, saw or ran is in it, and nothing is sent anywhere.

`tools/journals.py <host>` shows the ones of several computers next to each other, by time.
