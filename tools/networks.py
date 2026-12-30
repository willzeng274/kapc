#!/usr/bin/env python3
"""Connects two real computers with kapc across real networks, and says how well that works.

    tools/networks.py <folder with kaplet and kapc-agent> <kapc-relay> [part of a name ...]

Everything is inside one Linux computer: each computer, router and the internet between them is a
network namespace, and routers are the ones that Linux has. It needs root, iproute2, nftables,
conntrack, Xvfb, and the kernel modules sch_netem and sch_tbf. A container with --privileged is
enough. In each situation one computer invites the other, sees its screen, and in some of them the
network changes meanwhile. It fails if a picture does not come, or not by the way that it could.
"""

import contextlib
import dataclasses
import itertools
import json
import os
import pathlib
import queue
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from collections.abc import Callable

PATIENCE = 90  # Seconds until a situation has failed.
FIND_DIRECT = 30  # Seconds in which a direct way is found, if there is one.
RELAY, STUN = "5.1.0.1", ("5.1.0.2", "5.1.0.3")
STUN_PORT = 3478

DIRECT = {"local", "direct"}
ANY = DIRECT | {"relay"}
numbers = itertools.count(1)


def sh(command: str, check: bool = True) -> str:
    done = subprocess.run(command, shell=True, capture_output=True, text=True)
    if check and done.returncode != 0:
        raise RuntimeError(f"{command}: {done.stderr.strip()}")
    return done.stdout


class Place:
    """A network namespace, which has its own addresses, routes and firewall."""

    def __init__(self) -> None:
        self.name = f"kapc{next(numbers)}"
        sh(f"ip netns add {self.name}")
        self.run("ip link set lo up")

    def run(self, command: str, check: bool = True) -> str:
        return sh(f"ip netns exec {self.name} {command}", check)

    def rules(self, text: str) -> None:
        path = pathlib.Path(tempfile.gettempdir()) / f"{self.name}.nft"
        path.write_text("flush ruleset\n" + text)
        self.run(f"nft -f {path}")

    def remove(self) -> None:
        sh(f"ip netns delete {self.name}", check=False)


class Network(Place):
    """A switch that others are plugged into."""

    def __init__(self) -> None:
        super().__init__()
        self.run("ip link add switch type bridge")
        self.run("ip link set switch up")

    def plug(self, place: Place, card: str, address: str, isolated: bool = False) -> None:
        port = f"p{next(numbers)}"
        sh(f"ip link add {port} netns {self.name} type veth peer name {card} netns {place.name}")
        self.run(f"ip link set {port} master switch up")
        if isolated:
            self.run(f"bridge link set dev {port} isolated on")
        place.run(f"ip address add {address} dev {card}")
        place.run(f"ip link set {card} up")


class Router(Place):
    """Between a home and what is outside. Lets in only what answers something from inside."""

    def __init__(self, outside: Network, address: str, inside: str, gateway: str = "") -> None:
        super().__init__()
        self.inside, self.lan = inside, Network()
        outside.plug(self, "wan", address)
        self.lan.plug(self, "lan", f"{inside}.1/24")
        if gateway:
            self.run(f"ip route add default via {gateway}")
        self.run("sysctl -qw net.ipv4.ip_forward=1")
        self.set()

    def set(self, strict: bool = False, blocks: str = "") -> None:
        """strict: a new port for each destination. blocks: what does not get out."""
        self.rules(f"""
            table ip home {{
              chain out {{ type nat hook postrouting priority 100;
                oifname wan masquerade {"fully-random" if strict else ""}
              }}
              chain itself {{ type filter hook input priority 0; policy drop;
                ct state established,related accept
                iifname lan accept
              }}
              chain through {{ type filter hook forward priority 0; policy drop;
                {blocks}
                ct state established,related accept
                iifname lan accept
              }}
            }}""")

    def slow(self, how: str) -> None:
        """Both ways through this router, in the words of tc."""
        for card in ("wan", "lan"):
            self.run(f"tc qdisc replace dev {card} root {how}")

    def restart(self, seconds: float) -> None:
        self.run("ip link set wan down")
        self.run("conntrack -F", check=False)
        time.sleep(seconds)
        self.run("ip link set wan up")


class Computer(Place):
    def join(self, router: Router, isolated: bool = False) -> None:
        """Leaves the network where it was."""
        self.run("ip link delete wifi", check=False)
        router.lan.plug(self, "wifi", f"{router.inside}.{next(numbers) % 200 + 20}/24", isolated)
        self.run(f"ip route add default via {router.inside}.1")


class Program:
    def __init__(self, place: Place, command: list[str], **environment: str) -> None:
        self.lines: queue.Queue[str] = queue.Queue()
        self.process = subprocess.Popen(
            ["ip", "netns", "exec", place.name, *command],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
            text=True, bufsize=1, env=os.environ | environment,
        )
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self) -> None:
        for line in self.process.stdout:
            self.heard(line)

    def heard(self, line: str) -> None:
        self.lines.put(line)

    def say(self, line: str) -> None:
        self.process.stdin.write(line + "\n")

    def end(self) -> None:
        self.process.kill()
        self.process.wait()


class Device(Program):
    """kaplet, with a person who allows everything."""

    def heard(self, line: str) -> None:
        if "(y/n" in line:
            self.say("always" if "always" in line else "y")


class Agent(Program):
    """kapc-agent, asked as a model would."""

    def call(self, method: str, params: dict) -> dict:
        number = next(numbers)
        self.say(json.dumps({"jsonrpc": "2.0", "id": number, "method": method, "params": params}))
        end = time.monotonic() + PATIENCE
        while True:
            answer = json.loads(self.lines.get(timeout=max(end - time.monotonic(), 0.01)))
            if answer.get("id") == number:
                return answer["result"]

    def tool(self, name: str, **given: object) -> dict:
        return self.call("tools/call", {"name": name, "arguments": given})

    def invite(self) -> str:
        return re.search(r"kaplet:\S+", self.tool("invite")["content"][0]["text"])[0]

    def device(self) -> dict:
        content = self.tool("devices")["content"][0]["text"]
        devices = json.loads(content) if content.startswith("[") else []
        return devices[0] if devices else {}

    def sees(self) -> bool:
        device = self.device()
        if not device.get("online"):
            return False
        answer = self.tool("look", device=device["id"])
        return any(part["type"] == "image" for part in answer["content"])


def answer_stun(place: Place, address: str) -> Program:
    """Tells everyone how they look from outside, as in RFC 8489."""
    code = (
        "import socket, struct\n"
        "s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)\n"
        f"s.bind(({address!r}, {STUN_PORT}))\n"
        "while True:\n"
        "    ask, who = s.recvfrom(2048)\n"
        "    cookie = ask[4:8]\n"
        "    ip = bytes(a ^ b for a, b in zip(socket.inet_aton(who[0]), cookie))\n"
        "    seen = struct.pack('>HHBBH', 0x20, 8, 0, 1, who[1] ^ 0x2112) + ip\n"
        "    s.sendto(struct.pack('>HH', 0x101, len(seen)) + ask[4:20] + seen, who)\n"
    )
    return Program(place, [sys.executable, "-c", code])


class World:
    """The internet with a relay, two homes, and a computer in each."""

    def __init__(self, programs: pathlib.Path, relay: pathlib.Path) -> None:
        self.programs, self.relay_program = programs, relay
        self.folder = pathlib.Path(tempfile.mkdtemp(prefix="kapc-networks-"))
        self.internet = Network()
        self.server = Place()
        self.internet.plug(self.server, "wan", f"{RELAY}/16")
        for address in STUN:
            self.server.run(f"ip address add {address}/16 dev wan")
            answer_stun(self.server, address)
        self.start_relay()
        self.home = Router(self.internet, "5.1.1.1/16", "192.168.1")
        self.other = Router(self.internet, "5.1.2.1/16", "192.168.2")
        self.device_at, self.agent_at = Computer(), Computer()
        self.device_at.join(self.home)
        self.agent_at.join(self.other)

    def start_relay(self) -> None:
        self.relay = Program(
            self.server, [str(self.relay_program), "--address", RELAY, "--port", "80"])

    def restart_relay(self, seconds: float) -> None:
        self.relay.end()
        time.sleep(seconds)
        self.start_relay()

    def start(self, beside: str = "true", screen: str = "") -> None:
        """beside is a command on the screen of the computer that is used. screen is for Xvfb."""
        settings = {
            "KAPC_RELAY": f"http://{RELAY}/",
            "KAPC_STUN": " ".join(f"{address}:{STUN_PORT}" for address in STUN),
        }
        self.agent = Agent(
            self.agent_at, [str(self.programs / "kapc-agent"), str(self.folder / "agent"),
                            "--name", "Agent"], HOME=str(self.folder), **settings)
        self.agent.call("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                       "clientInfo": {"name": "networks", "version": "1"}})
        home = self.folder / "device"
        home.mkdir(exist_ok=True)
        self.device = Device(
            self.device_at, ["xvfb-run", "-a", "-s", f"-screen 0 1280x720x24 {screen}",
                             "sh", "-c", f'{beside} & exec "$0" "$@"',
                             str(self.programs / "kaplet"),
                             *(["join", self.agent.invite()] if not self.agent.device() else [])],
            HOME=str(home), XDG_DATA_HOME=str(home), **settings)

    def restart(self) -> None:
        """Both computers, which know each other already."""
        self.stop(self.device_at)
        self.stop(self.agent_at)
        self.start()

    @staticmethod
    def stop(place: Place) -> None:
        for process in sh(f"ip netns pids {place.name}", check=False).split():
            with contextlib.suppress(ProcessLookupError):
                os.kill(int(process), signal.SIGKILL)

    def sleep(self, seconds: float) -> None:
        """Of the computer that is used, without a word to anyone."""
        processes = sh(f"ip netns pids {self.device_at.name}").split()
        for what in (signal.SIGSTOP, signal.SIGCONT):
            for process in processes:
                with contextlib.suppress(ProcessLookupError):
                    os.kill(int(process), what)
            if what == signal.SIGSTOP:
                time.sleep(seconds)

    def end(self) -> None:
        for place in (self.device_at, self.agent_at, self.server):
            self.stop(place)
        for line in sh("ip netns list").splitlines():
            sh(f"ip netns delete {line.split()[0]}", check=False)
        shutil.rmtree(self.folder, ignore_errors=True)


@dataclasses.dataclass
class Situation:
    name: str
    ways: set[str]  # By which it has to work in the end.
    before: Callable[[World], object] = lambda world: None
    after: Callable[[World], object] | None = None  # Once there was a picture.


def same_network(world: World, isolated: bool = False) -> None:
    world.device_at.join(world.home, isolated)
    world.agent_at.join(world.home, isolated)


def behind_carrier(world: World) -> None:
    carrier = Router(world.internet, "5.1.3.1/16", "100.64.3")
    home = Router(carrier.lan, "100.64.3.2/24", "192.168.3", gateway="100.64.3.1")
    world.device_at.join(home)


def small_packets(world: World) -> None:
    """As with a VPN whose router says nothing about what it throws away."""
    world.home.run("ip link set wan mtu 1300")
    world.home.set(blocks="meta l4proto icmp drop")


def after_restart(world: World, change: Callable[[], object]) -> None:
    """Then they met on their own network, and not at the relay."""
    world.relay.end()
    world.restart()
    wait(world.agent.sees, PATIENCE)
    world.start_relay()
    time.sleep(15)  # Longer than a computer waits before it tries the relay again.
    change()


NO_UDP = "meta l4proto udp drop"
ONLY_WEB = "iifname lan meta l4proto udp drop; iifname lan tcp dport != { 80, 443 } drop"

SITUATIONS = [
    Situation("same network", DIRECT, same_network),
    Situation("same network that keeps its computers apart", ANY,
              lambda world: same_network(world, isolated=True)),
    Situation("two homes", DIRECT),
    Situation("one strict router", ANY, lambda world: world.home.set(strict=True)),
    Situation("two strict routers", {"relay"},
              lambda world: (world.home.set(strict=True), world.other.set(strict=True))),
    Situation("two routers in a row", DIRECT, behind_carrier),
    Situation("no UDP", {"relay"}, lambda world: world.home.set(blocks=NO_UDP)),
    Situation("only the web", {"relay"}, lambda world: world.home.set(blocks=ONLY_WEB)),
    Situation("small packets only", ANY, small_packets),
    Situation("poor Wi-Fi", DIRECT,
              lambda world: world.home.slow("netem delay 20ms 15ms loss 3%")),
    Situation("far away", DIRECT, lambda world: world.home.slow("netem delay 75ms")),
    Situation("1 Mbit/s", ANY,
              lambda world: world.home.slow("tbf rate 1mbit burst 16kb latency 400ms")),
    Situation("leaves home", DIRECT, same_network,
              lambda world: world.agent_at.join(world.other)),
    Situation("leaves home after a restart there", DIRECT, same_network,
              lambda world: after_restart(world, lambda: world.agent_at.join(world.other))),
    Situation("a firewall at home after a restart there", {"relay"}, same_network,
              lambda world: after_restart(world, lambda: world.agent_at.rules(
                  "table inet wall { chain out { type filter hook output priority 0;"
                  "\nmeta l4proto udp drop\n}\n}"))),
    Situation("comes home", DIRECT, after=lambda world: world.agent_at.join(world.home)),
    Situation("goes where there is no UDP", {"relay"},
              after=lambda world: world.other.set(blocks=NO_UDP)),
    Situation("the computer that is used moves", DIRECT, same_network,
              lambda world: world.device_at.join(world.other)),
    Situation("both move at once", DIRECT, after=lambda world: (
        world.device_at.join(world.other), world.agent_at.join(world.home))),
    Situation("the router restarts", DIRECT, after=lambda world: world.home.restart(20)),
    Situation("the relay restarts", {"relay"}, lambda world: world.home.set(blocks=NO_UDP),
              lambda world: world.restart_relay(20)),
    Situation("sleeps for a minute", DIRECT, after=lambda world: world.sleep(60)),
]


def wait(what: Callable[[], bool], seconds: float) -> float:
    start = time.monotonic()
    while not what():
        if time.monotonic() - start > seconds:
            raise TimeoutError(f"nothing after {seconds:.0f} s")
        time.sleep(0.1)
    return time.monotonic() - start


def attempt(situation: Situation, programs: pathlib.Path, relay: pathlib.Path) -> str:
    world = World(programs, relay)
    try:
        situation.before(world)
        world.start()
        result = f"picture after {wait(world.agent.sees, PATIENCE):.1f} s"
        if situation.after:
            wait(lambda: world.agent.device().get("route") in ANY, FIND_DIRECT)
            time.sleep(5)  # Both told each other where they can be met.
            situation.after(world)
            time.sleep(1)  # A picture from before may still be on its way.
            result += f", again after {wait(world.agent.sees, PATIENCE):.1f} s"
        way = lambda: world.agent.device().get("route")
        try:
            found = wait(lambda: way() in situation.ways, FIND_DIRECT)
        except TimeoutError:
            raise TimeoutError(f"{result}, but by the way: {way()}") from None
        device = world.agent.device()
        return f"{result}, {device['route']} after {found:.0f} s, {device['delay_ms']} ms"
    finally:
        world.end()


def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    programs, relay = (pathlib.Path(each).resolve() for each in sys.argv[1:3])
    wanted = [each for each in SITUATIONS
              if len(sys.argv) == 3 or any(part in each.name for part in sys.argv[3:])]
    failed = 0
    for situation in wanted:
        try:
            print(f"ok      {situation.name}: {attempt(situation, programs, relay)}", flush=True)
        except (TimeoutError, queue.Empty, RuntimeError, BrokenPipeError) as error:
            failed += 1
            print(f"FAILED  {situation.name}: {error or 'no answer'}", flush=True)
    sys.exit(f"{failed} of {len(wanted)} failed" if failed else 0)


if __name__ == "__main__":
    main()
