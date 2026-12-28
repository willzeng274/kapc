#!/usr/bin/env python3
"""Puts what happened on several computers next to each other, by time.

    tools/journals.py usersM4-Pro.local [other hosts] [--minutes 30] [--about second,trouble]

The first column is this computer, and the others come over ssh. Clocks that differ are not put
right, but each file says at the same moment that they connected.
"""

import argparse
import datetime
import pathlib
import subprocess

JOURNAL = "Library/Application Support/kapc/journal"


def lines_of(host: str | None) -> list[str]:
    if host is None:
        folder = pathlib.Path.home()
        parts = [folder / (JOURNAL + end) for end in (".old", "")]
        return "".join(part.read_text() for part in parts if part.exists()).splitlines()
    command = f"cat '{JOURNAL}.old' '{JOURNAL}' 2>/dev/null"
    done = subprocess.run(["ssh", host, command], capture_output=True, text=True, check=False)
    return done.stdout.splitlines()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("hosts", nargs="+")
    parser.add_argument("--minutes", type=float, default=30)
    parser.add_argument("--about", help="only these, with commas between them")
    given = parser.parse_args()

    since = datetime.datetime.now(datetime.UTC) - datetime.timedelta(minutes=given.minutes)
    start = since.strftime("%Y-%m-%dT%H:%M:%S")
    about = set(given.about.split(",")) if given.about else None
    found = []
    for name, host in [("here", None), *((host.split(".")[0], host) for host in given.hosts)]:
        for line in lines_of(host):
            time, _, rest = line.partition(" ")
            if time >= start and (about is None or rest.split(" ")[0] in about):
                found.append((time, name, rest))
    widest = max((len(name) for _, name, _ in found), default=0)
    for time, name, rest in sorted(found):
        print(time[11:23], name.ljust(widest), rest)


if __name__ == "__main__":
    main()
