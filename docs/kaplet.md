# kaplet

`kaplet` lets others use a computer from a terminal, for example a server. It is an app of its own on macOS, and comes with kapc elsewhere.

```sh
kaplet                    # let paired computers use this one
kaplet pair <host>        # pair with another one first, with a code
kaplet invite             # make an invitation
kaplet join <invitation>  # pair with the one that made it, without a code
kaplet update             # get the newest version
```

An invitation works once and for an hour. A computer that comes with one may do nothing at first. kaplet asks in the terminal the first time that it wants to see the screen or use the mouse and keyboard, and only then asks the system, one thing at a time. Without a terminal, everything new is refused.

Type `stop` to end every session, command and open port. Nobody can use the computer again until you type `start`.

kaplet and kapc are the same computer for others, with the same pairings, so only one of them can run at a time.
