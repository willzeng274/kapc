# kapc-relay

A relay for [kapc](../README.md). Two computers that cannot reach each other, because both are behind a router, meet here. It passes packets on that it cannot read, because the computers encrypt them for each other. It does see their IP addresses, and when and how much they send.

## Run your own

You need [Rust](https://rustup.rs) and a computer that others can reach.

```sh
cargo install --git https://github.com/willzeng274/kapc kapc-relay
kapc-relay --port 7072
```

Then enter its address, for example `http://203.0.113.7:7072/`, in the settings of kapc under **Relay for invitations**. The person you invite has to do the same.

Everyone who knows the address can use your relay. Put a proxy with HTTPS in front if you want an address that starts with `https://`. Tell the relay in which header the proxy names the visitor, because otherwise everyone counts as one address. Programs on the same computer that connect without it are not counted:

```sh
kapc-relay --address 127.0.0.1 --ip-header cf-connecting-ip
```

## Computers in the same network

When the relay is at home, computers there would send everything to the internet and back. Tell it where they can reach it instead:

```sh
kapc-relay --near http://192.168.1.5:7072
```

kapc on macOS and Linux tries that address next to the usual one, and changes to it if it answers clearly faster. Only addresses of a private network or a tailnet count. On that way the relay sees the same as before, and the packets are encrypted as always.

## Limits

| Option | Default | What it limits |
| --- | --- | --- |
| `--computers` | 2000 | Computers that are connected at once |
| `--per-address` | 20 | How many of them come from one IP address |
| `--tries` | 60 | Connections a minute from one IP address |
| `--speed` | 4000 | Kilobytes a second for each IP address |
| `--total-speed` | 10000 | Kilobytes a second for everyone together |

For IPv6, a whole /64 network counts as one address. Whoever is refused gets status 429 or 503 with the reason, and kapc shows it.

## Log

It writes a line when a computer connects, leaves or is refused, with the IP address, how long it stayed, how much it sent, and why it ended. It never writes what is in a packet.

## In your own server

`kapc_relay::Relay` is a library for [axum](https://github.com/tokio-rs/axum). You tell it the IP address of each visitor, or none for those that nobody has to count.
