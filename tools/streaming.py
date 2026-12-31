#!/usr/bin/env python3
"""Uses a computer with a moving screen across real networks, and says how well that went.

    tools/streaming.py <folder with kaplet and kapc-agent> <kapc-relay> [part of a name ...]

It has the same networks as networks.py, made worse in the router by Linux itself. In each of them
text scrolls on the computer that is used for a while, and someone moves the mouse and types there.

  start       pictures each second while the rate is not known yet, on average
  pictures    each second after that, the usual one and the worst
  old         how long ago a picture was drawn when it is there, read from the picture itself
  detail      how much of the edges of letters is left while they move. Whole pictures have 100%
  still       how close the last picture is to the real screen 3 seconds after it stopped. Text
              looks clean from about 35 dB
  width       of the pictures while it moves, of 1280 pixels
  input       from the request until the program there has the first key
  keys, moves those that arrived in the right order, of all

It needs what networks.py does, and Pillow.
"""

import base64
import dataclasses
import io
import math
import os
import pathlib
import queue
import re
import shutil
import statistics
import sys
import tempfile
import threading
import time
from collections.abc import Callable

from networks import PATIENCE, RELAY, Program, World, wait
from PIL import Image, ImageChops, ImageStat
from screen import BITS, SQUARE, WIDTH, milliseconds

MOVES_FOR = 45  # Seconds
SETTLES_IN = 8  # Until the rate is found.
WORDS = "the quick brown fox jumps over the lazy dog while packets get lost on the way".split()


@dataclasses.dataclass
class Case:
    name: str
    network: str  # In the words of tc. Both ways.
    during: Callable[[World], object] = lambda world: None  # In the middle of it.


def shape(world: World, network: str) -> None:
    world.home.slow(f"netem {network}")


def drop_and_recover(world: World) -> None:
    shape(world, "delay 10ms rate 2mbit limit 80")
    time.sleep(12)
    shape(world, "delay 10ms rate 20mbit limit 200")


def upload(world: World) -> None:
    """Someone at home sends a large file at the same time."""
    port = 9000
    Program(world.server, [sys.executable, "-c", f"""
import socket
guest, _ = socket.create_server(("{RELAY}", {port})).accept()
while guest.recv(1 << 16): pass
"""])
    time.sleep(0.5)
    Program(world.device_at, [sys.executable, "-c", f"""
import socket
server = socket.create_connection(("{RELAY}", {port}))
while True: server.sendall(bytes(1 << 16))
"""])


CASES = [
    Case("good Wi-Fi", "delay 3ms 1ms rate 50mbit limit 400"),
    Case("1% loss", "delay 10ms 2ms loss 1% rate 20mbit limit 300"),
    Case("3% loss, 60 ms there and back", "delay 30ms 4ms loss 3% rate 10mbit limit 200"),
    Case("8% loss, 40 ms there and back", "delay 20ms 4ms loss 8% rate 10mbit limit 200"),
    Case("losses in bursts", "delay 15ms 2ms loss gemodel 1% 20% rate 10mbit limit 200"),
    Case("3 Mbit/s", "delay 15ms rate 3mbit limit 100"),
    Case("1 Mbit/s", "delay 15ms rate 1mbit limit 40"),
    Case("20 falls to 2 Mbit/s, and back", "delay 10ms rate 20mbit limit 200", drop_and_recover),
    Case("next to an upload", "delay 10ms rate 10mbit limit 300", upload),
]


def age(picture: Image.Image) -> float | None:
    """In milliseconds. Nothing if the time cannot be read."""
    scale = picture.width / WIDTH
    bits = 0
    for bit in range(BITS):
        level = picture.getpixel((int((bit + 0.5) * SQUARE * scale), int(SQUARE / 2 * scale)))
        if 80 < level < 175:
            return None
        bits |= (level < 128) << bit
    late = (milliseconds() - bits) % (1 << BITS)
    return late if late < PATIENCE * 1000 else None


def edges(picture: Image.Image) -> float:
    top = picture.height // 10
    one = picture.crop((0, top, picture.width - 1, picture.height))
    other = picture.crop((1, top, picture.width, picture.height))
    return ImageStat.Stat(ImageChops.difference(one, other)).mean[0]


def screen_in(folder: pathlib.Path) -> Image.Image:
    """What Xvfb shows, from its file in the format of xwd."""
    data = (folder / "Xvfb_screen0").read_bytes()
    header = [int.from_bytes(data[at:at + 4], "big") for at in range(0, 100, 4)]
    size, width, height, line, colours = (header[at] for at in (0, 4, 5, 12, 19))
    pixels = data[size + 12 * colours:]
    return Image.frombytes("RGB", (width, height), pixels, "raw", "BGRX", line).convert("L")


def image_in(answer: dict) -> Image.Image | None:
    for part in answer["content"]:
        if part["type"] == "image":
            return Image.open(io.BytesIO(base64.b64decode(part["data"]))).convert("L")
    return None


def see(world: World, device: str) -> Image.Image:
    end = time.monotonic() + PATIENCE
    while True:
        answer = world.agent.tool("look", device=device)
        if picture := image_in(answer):
            return picture
        if time.monotonic() > end:
            raise RuntimeError(answer["content"][0]["text"])


def usual(values: list[float]) -> float:
    return statistics.median(values) if values else math.nan


def most(values: list[float]) -> float:
    """Nine of ten are no more than this."""
    return sorted(values)[int(0.9 * (len(values) - 1))] if values else math.nan


def seconds_in(journal: pathlib.Path) -> list[dict[str, float]]:
    return [{name: float(value) for name, value in re.findall(r"(\w+)=(-?\d+)(?= |$)", line)}
            for line in journal.read_text().splitlines()
            if " second " in line and "we_use_it=yes" in line]


def attempt(case: Case, programs: pathlib.Path, relay: pathlib.Path) -> str:
    world = World(programs, relay)
    files = pathlib.Path(tempfile.mkdtemp(prefix="kapc-streaming-"))
    try:
        shape(world, case.network)
        go, log = files / "go", files / "log"
        script = pathlib.Path(__file__).with_name("screen.py")
        world.start(
            beside=f"(until [ -e {go} ]; do sleep 0.1; done; "
                   f"{sys.executable} {script} {MOVES_FOR} {log})",
            screen=f"-fbdir {files}")
        wait(world.agent.sees, PATIENCE)
        device = world.agent.device()["id"]
        journal = world.folder / "agent/journal"
        go.touch()
        wait(log.exists, 10)
        began = time.monotonic()
        at_first = len(seconds_in(journal))
        time.sleep(SETTLES_IN)
        before = len(seconds_in(journal))
        change = threading.Timer(4, case.during, [world])
        change.start()

        # Places are in the picture that was seen last, which is smaller on a slow network.
        width = see(world, device).width
        ages, details, widths, sent, asked = [], [], [], [], []
        while time.monotonic() - began < MOVES_FOR - 4:
            turn = len(sent)
            x, y = 100 + turn * 97 % 1000, 100 + turn * 61 % 500
            sent.append((x, y, WORDS[turn % len(WORDS)] + " "))
            asked.append(time.monotonic())
            place = {"x": x * width // WIDTH, "y": y * width // WIDTH}
            answer = world.agent.tool("use", device=device,
                                      steps=[{"move": place}, {"write": sent[-1][2]}])
            if answer.get("isError"):
                raise RuntimeError(answer["content"][0]["text"])
            if picture := image_in(answer):
                width = picture.width
                if (late := age(picture)) is not None:
                    ages.append(late)
                details.append(edges(picture))
                widths.append(width)
        all_seconds = seconds_in(journal)
        start = statistics.fmean(each["pictures"] for each in all_seconds[at_first:before])
        seconds = all_seconds[before:]
        change.join()
        time.sleep(max(began + MOVES_FOR + 3 - time.monotonic(), 0))
        last = see(world, device)
        real = screen_in(files).resize(last.size)
        error = ImageStat.Stat(ImageChops.difference(last, real)).rms[0]
        still = 20 * math.log10(255 / max(error, 0.1))

        events = [line.split() for line in log.read_text().splitlines()]
        typed = [(float(at), bytes.fromhex(what[0]).decode())
                 for at, kind, *what in events if kind == "key"]
        moves = [tuple(int(each) for each in what) for _, kind, *what in events if kind == "move"]
        wanted = "".join(word for _, _, word in sent)
        text = "".join(letter for _, letter in typed)
        inputs, letters = [], 0
        if text == wanted:
            for at, (_, _, word) in zip(asked, sent):
                inputs.append((typed[letters][0] - at) * 1000)
                letters += len(word)
        near = 4  # A pixel of the smallest picture is as large as this.
        rest = iter(moves)
        arrived = sum(any(abs(x - at[0]) <= near and abs(y - at[1]) <= near for at in rest)
                      for x, y, _ in sent)
        pictures = [each["pictures"] for each in seconds]
        rate = usual([each["picture_kbps"] for each in seconds]) / 1000
        return (f"start {start:2.0f}  pictures {usual(pictures):2.0f} (worst {min(pictures, default=0):2.0f})  "
                f"old {usual(ages):4.0f} ms (90% {most(ages):4.0f})  "
                f"detail {100 * usual(details) / edges(real):3.0f}%  still {still:2.0f} dB  "
                f"input {usual(inputs):3.0f} ms (90% {most(inputs):3.0f})  "
                f"width {usual(widths):.0f}  keys {len(text)} of {len(wanted)}{'' if text == wanted else ' WRONG'}, "
                f"moves {arrived} of {len(sent)}  {rate:4.1f} Mbit/s")
    finally:
        if keep := os.environ.get("KEEP"):  # The journals of both, to look into later.
            for name in ("agent/journal", "device/kapc/journal"):
                if (journal := world.folder / name).exists():
                    shutil.copy(journal, pathlib.Path(keep) / f"{case.name.replace('/', ' ')} {name.split('/')[0]}")
        world.end()


def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    programs, relay = (pathlib.Path(each).resolve() for each in sys.argv[1:3])
    failed = 0
    for case in CASES:
        if len(sys.argv) > 3 and not any(each in case.name for each in sys.argv[3:]):
            continue
        try:
            print(f"{case.name:31} {attempt(case, programs, relay)}", flush=True)
        except (TimeoutError, queue.Empty, RuntimeError, BrokenPipeError) as error:
            failed += 1
            print(f"{case.name:31} FAILED: {error or 'no answer'}", flush=True)
    sys.exit(failed)


if __name__ == "__main__":
    main()
