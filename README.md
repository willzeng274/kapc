# kapc

Use one computer from another, with its screen, sound, files and clipboard. An AI agent can work on it next to you. It works between macOS, Windows and Linux, and nobody needs an account.

[![Two men with blue caps row one red boat](web/rowers.jpeg)](https://kapc.awz.run)

**[Try it in your browser](https://kapc.awz.run)**

## Install

Download the latest beta for macOS, Windows or Debian from [Releases](https://github.com/willzeng274/kapc/releases/latest).

To build it yourself, you need CMake, Ninja and Qt 6.8, and [Building](docs/building.md) says what else.

```sh
git clone https://github.com/willzeng274/kapc && cd kapc
cmake --preset release
cmake --build --preset release --target package
```

## Connect

1. Open kapc on two computers on the same network.
2. On one press **Add a device**, then **Pair**, and type the code that the other one shows.
3. Press **Control screen**.

A Mac can [share an iPhone](docs/systems.md#iphones) too, which then shows up as a device of its own.

A server without a window runs `kaplet`:

```sh
kaplet pair <host>
```

An agent gets an MCP server with its own devices:

```sh
kapc-agent ~/my-agent --name "My agent"
```

> [!WARNING]
> kapc is young. It is at home on macOS, and has only been tested in Wine for Windows.

[Connecting](docs/connecting.md) · [Agents](docs/agents.md) · [kaplet](docs/kaplet.md) · [macOS, Windows and Linux](docs/systems.md) · [Building](docs/building.md) · [Design](docs/design.md) · [AGPL-3.0](LICENSE)
