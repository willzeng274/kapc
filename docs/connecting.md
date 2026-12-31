# Connecting

## Pairing

1. Open kapc on two computers on the same network.
2. On one of them press **Add a device**, then **Pair** next to the other one.
3. Type the code that the other computer shows, and approve it there.

A computer that is somewhere else can be added by its name or address, for example one from a VPN. kapc needs UDP port 48650.

Once they are paired, they find each other from anywhere, without a VPN and without another code. Both have to be on, and they have to have been connected once since version 0.1.0-beta.207. **Reachable from anywhere** in the settings turns that off.

## Inviting someone from anywhere

1. Press **Add a device**, then **Invite someone**. The invitation is copied, and you send it to one person.
2. They open kapc, press **Add a device**, and paste it in place of an address. On macOS they can also open it as a link.

It works once and for an hour, on any network, and without a code. The two computers find each other again by themselves, also after a restart.

Nothing is allowed at first. Whoever wants to use the other computer presses **Control screen**, and the person there is asked for the screen, and then for the mouse and keyboard. Later they are asked once for each session.

## What each device may do

Each device can be kept from the screen, the mouse, the keyboard, or the clipboard in its settings. Several people can use one computer at the same time, for example one with the mouse while another types. Nobody has to wait for a turn. Running commands and sharing this computer are off until someone allows them.

## Calling

Press **Call** next to a device. It rings there, and nobody hears anything before someone joins. Everyone joins muted and hears the others. The plus in the bar asks someone else into the call, and they do not have to know each other's computers.

You can mute anyone for everyone, and only they can turn their microphone on again. Whoever leaves does not end the call for the others, but their computer has to stay on if the others were only connected through it. On Windows and Linux, whoever is in a call with you does not hear what plays on your computer meanwhile, because they would hear themselves in it.

## Files

A file goes on where it stopped, also after either computer started again. At the end both compare all of it, so it is complete or it is not there.

## Games

While you control another computer, your mouse and keyboard only work there, and the pointer stays inside its picture. Press Control, Option, Command and Escape to get both back, and click the picture to go on. The bar says where they work. In a Wayland session, the pointer can still leave the picture.

From a Mac, swipes with three or four fingers work there too, such as for Mission Control or the next desktop. A Mac with macOS 26 or older follows your fingers. macOS 27 and Windows get their shortcut for it.

Some games hold the mouse and want to know how far it moves. While you use the other computer, press the mouse in the bar. Your pointer then stays where it is, until you press Control, Option, Command and Escape or go to another window. It does not work from a computer with Wayland.

## Stopping

While someone uses your computer, the keyboard button in the bar takes the mouse and keyboard back. They can still watch, and cannot take control again until you press the button once more. Control, Option, Command and Escape together do the same for everyone who uses it. That is Control, Alt, Windows and Escape elsewhere. Wayland does not pass them on.

**Stop everyone** in the window of kapc ends all sessions, commands and open ports. Nobody can use the computer until you press **Allow again**.

While you use another computer, the same keys give the keyboard back to the one you sit at.

## The relay

Two computers that cannot reach each other, because both are behind a router, can meet at a relay. kapc stays connected to `relay.awz.run` for that while **Reachable from anywhere** is on and it is paired with someone, or after an invitation. A relay passes packets on that it cannot read, because the two computers encrypt them for each other. It does see their IP addresses, and when and how much they talk. The settings or `KAPC_RELAY` name another one.

Anyone can run one. [`kapc-relay`](../relay/README.md) is a small program for that, with limits for each IP address and for everyone together. `relay.awz.run` is one of them, and anyone may use it. Both computers need its address in their settings, and an invitation says which one that is.

## The direct way

From the relay they look for a direct way, which is faster. Each asks public servers how it looks from outside (STUN) and its router for a port (PCP, NAT-PMP or UPnP), and tells the other one through the encrypted connection. Then both try all addresses at the same time. The first that answers is used, and the relay takes over again when it ends. This only happens while there is nothing but the relay. It works with most routers at home. Where one gives a new port for each destination, as in many companies and mobile networks, it needs the other side to open one, and otherwise the relay stays. `KAPC_STUN` names other servers.
