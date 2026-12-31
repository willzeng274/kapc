#!/usr/bin/env python3
"""Finds out what the numbers in the code are good for.

    tools/constants.py check                    lists numbers without a word about why
    tools/constants.py try net/rate.cpp         halves and doubles each number in a file, and says
                                              what gets better or worse

Trying needs the benchmarks, which it builds. They say how well kapc works on different networks,
see net/bench/numbers.cpp and video/bench/sender.cpp. A difference only counts when it is larger
than chance, with the same random numbers in both. A number that never makes one is not needed, or
the benchmarks do not have a case for it.

Options of try:
  --only kName,kOther     only these
  --by 0.5,2              other factors
  --runs 6                how often to measure each
  --at-once 4             how many benchmarks run at the same time
  --build <folder>        only makes the program there, for another computer
  --program <file>        uses one that was made before
"""

from __future__ import annotations

import argparse
import collections
import concurrent.futures
import json
import math
import os
import pathlib
import re
import shlex
import statistics
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
BUILD = ROOT / "build/benchmark"
BENCHMARKS = {"net": "net_numbers", "video": "video_numbers"}

NUMBER = re.compile(
    r"^(?P<before>\s*(?:static |inline )*constexpr )(?P<type>[\w:]+(?:::duration)?) "
    r"(?P<name>k[A-Z]\w*)(?:\{(?P<braces>[^{}]*\d[^{}]*)\}| = (?P<value>[^;{}\[\]\"]*\d[^;{}\[\]\"]*));",
    re.M)


def output(*command: str | os.PathLike) -> str:
    return subprocess.check_output(command, cwd=ROOT, text=True)


# ---- check ----

DECLARED = re.compile(
    r"^\s*(?:pub )?(?:static |inline )*(?:constexpr|const) [^()=]*?\b(?:k[A-Z]\w*|[A-Z][A-Z_]{2,})\b[^()=;]*"
    r"(?:=|\{)[^;]*\d")


# A time in the middle of the code. One second is mostly there to count something for each.
UNNAMED = re.compile(r"\b(?!1u?s\b)[1-9]\d*(?:us|ms|s|min|h)\b|chrono::(?:\w+seconds|minutes|hours)\{[1-9](?!s\})")


def is_given(code: str) -> bool:
    """Codes and bits come from a system or a protocol, and text is no number."""
    value = re.split(r"\b(?:k[A-Z]\w*|[A-Z][A-Z_]{2,})\b(?:\[\])?", code, maxsplit=1)[-1]
    value = re.sub(r"0x[\dA-Fa-f']+|\"[^\"]*\"|'[^']*'|\bk[A-Z]\w*|\b\w*[A-Za-z_]\w*\b(?=[({:<])", "", value)
    numbers = re.findall(r"(?<![\w.])\d[\d.']*", value)
    is_time = "chrono::" in code or "Duration" in code or re.search(r"\d(?:h|min|s|ms|us)\b", value)
    return not is_time and all(number in ("0", "1") for number in numbers)


def without_reason(path: pathlib.Path) -> list[tuple[int, str]]:
    """A comment counts for the numbers right below it, up to the next empty line."""
    found, has_reason = [], False
    for number, line in enumerate(path.read_text().splitlines(), 1):
        code, _, comment = line.partition("//")
        if not line.strip():
            has_reason = False
        elif not code.strip():
            has_reason = True
        elif DECLARED.match(code):
            if not has_reason and not comment and not is_given(code):
                found.append((number, line.strip()))
        else:
            if UNNAMED.search(code) and not has_reason and not comment:
                found.append((number, line.strip()))
            has_reason &= "constexpr" in code
    return found


def check() -> int:
    files = output("git", "ls-files", "*.cpp", "*.hpp", "*.mm", "*.rs").split()
    count = 0
    for file in files:
        if "/tests/" in file or "/bench/" in file:
            continue
        for number, line in without_reason(ROOT / file):
            print(f"{file}:{number}: {line}")
            count += 1
    print(f"{count} numbers do not say why they are what they are.")
    return min(count, 1)


# ---- try ----

FACTOR = """
#include <cstdlib>
#include <string_view>
namespace {
double factorOf(const std::string_view name) {
  static const char* const which = std::getenv("NUMBER");
  static const char* const factor = std::getenv("FACTOR");
  return which != nullptr && factor != nullptr && name == which ? std::atof(factor) : 1;
}
} // namespace
"""


def is_near_one(value: str) -> bool:
    """Those say how much more or less, so only what is above or below one changes."""
    return re.fullmatch(r"[\d.]+", value) is not None and 0.7 < float(value) < 2.6 and float(value) != 1


def adjustable(source: str) -> tuple[str, list[str]]:
    names = []

    def change(match: re.Match) -> str:
        name, kind = match["name"], match["type"]
        value = (match["value"] or match["braces"]).strip()
        before = match["before"].replace("constexpr", "const")
        factor = f'factorOf("{name}")'
        if kind == "double":
            new = f"1 + ({value} - 1) * {factor}" if is_near_one(value) else f"({value}) * {factor}"
        elif kind in ("int", "std::size_t", "std::int64_t"):
            new = f"static_cast<{kind}>(({value}) * {factor})"
        elif kind == "auto" or "duration" in kind or "chrono" in kind:
            if not re.search(r"\d(ms|us|s|min)\b|k[A-Z]", value) and kind == "auto":
                return match[0]
            unit = kind
            if kind == "auto": # Fine enough for half of it.
                is_short = re.search(r"us|(?<!\d)[1-9]ms", value)
                unit = "std::chrono::microseconds" if is_short else "std::chrono::milliseconds"
            new = (f"std::chrono::duration_cast<{unit}>("
                   f"std::chrono::duration<double, std::micro>{{{value}}} * {factor})")
        else:
            return match[0]
        names.append(name)
        return f"{before}{kind} {name} = {new};"

    changed = NUMBER.sub(change, source)
    includes = [match.end() for match in re.finditer(r"^#include .*$", changed, re.M)]
    return changed[:includes[-1]] + FACTOR + changed[includes[-1]:], names


def build(file: str, folder: pathlib.Path) -> tuple[pathlib.Path, list[str]]:
    target = BENCHMARKS[pathlib.Path(file).parts[0]]
    subprocess.run(["cmake", "--preset", "benchmark"], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["cmake", "--build", BUILD, "--target", target], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    folder.mkdir(parents=True, exist_ok=True)
    source, names = adjustable((ROOT / file).read_text())
    changed = folder / pathlib.Path(file).name
    changed.write_text(source)
    commands = json.loads((BUILD / "compile_commands.json").read_text())
    compiles = shlex.split(next(each["command"] for each in commands if each["file"] == str(ROOT / file)))
    compiled = folder / "changed.o"
    compiles[compiles.index("-o") + 1] = str(compiled)
    compiles[-1] = str(changed)
    compiles += ["-I", str((ROOT / file).parent), "-Wno-error"]
    subprocess.run([each for each in compiles if each != "-Werror"], cwd=BUILD, check=True)
    # What an object has is not taken from a library any more.
    links = output("ninja", "-C", BUILD, "-t", "commands", target).splitlines()[-1]
    program = folder / target
    where = re.search(rf"-o (\S*{target})\b", links)[1]
    links = links.replace(f"-o {where}", f"{shlex.quote(str(compiled))} -o {shlex.quote(str(program))}", 1)
    subprocess.run(links, shell=True, cwd=BUILD, check=True, stdout=subprocess.DEVNULL)
    (folder / "names").write_text("\n".join(names))
    return program, names


Measured = dict[tuple[str, str], tuple[float, str]]


def measure(program: pathlib.Path, name: str, factor: float, run: int) -> Measured | None:
    environment = {**os.environ, "NUMBER": name, "FACTOR": str(factor)}
    try:
        text = subprocess.run([program, str(run * 100)], env=environment, capture_output=True,
                              text=True, timeout=600).stdout
    except subprocess.TimeoutExpired:
        return None
    lines = [line.split("\t") for line in text.splitlines()]
    return {(case, what): (float(value), better) for case, what, value, better in lines}


def differences(usual: list[Measured], now: list[Measured | None]) -> list[str] | None:
    """Both have the same seeds in the same order, so each run is compared with its own."""
    if any(each is None or len(each) < len(usual[0]) for each in now):
        return None
    found = []
    for key, (_, better) in usual[0].items():
        before = statistics.fmean(each[key][0] for each in usual)
        changes = [after[key][0] - each[key][0] for each, after in zip(usual, now)]
        change = statistics.fmean(changes)
        # Four standard errors, because so many are compared, and something that someone could notice.
        chance = 4 * statistics.stdev(changes) / len(changes) ** 0.5 if len(changes) > 1 else 0
        if abs(change) <= chance or abs(change) < max(0.05 * abs(before), 1):
            continue
        is_better = (change < 0) == (better == "less")
        found.append(f"{'+' if is_better else '-'} {key[0]}: {key[1]} {before:.4g} -> {before + change:.4g}")
    return found


def overall(usual: list[Measured], now: list[Measured]) -> str:
    """How much better everything is on average, where twice as good counts as much as half as bad."""
    each_run = []
    for before, after in zip(usual, now):
        gains = [math.log((after[key][0] + 1) / (value + 1)) * (1 if better == "more" else -1)
                 for key, (value, better) in before.items()]
        each_run.append(100 * statistics.fmean(gains))
    error = statistics.stdev(each_run) / len(each_run) ** 0.5 if len(each_run) > 1 else 0
    return f"{statistics.fmean(each_run):+.1f}% (+-{2 * error:.1f})"


def try_numbers(options: argparse.Namespace) -> int:
    folder = pathlib.Path(options.build or BUILD / "numbers").resolve()
    if options.program:
        program = pathlib.Path(options.program).resolve()
        names = (program.parent / "names").read_text().split()
    else:
        program, names = build(options.file, folder)
        if options.build:
            print(f"{program}, with {len(names)} numbers")
            return 0
    if options.only:
        names = [name for name in names if name in options.only.split(",")]
    factors = [float(each) for each in options.by.split(",")]
    results = collections.defaultdict(dict)
    with concurrent.futures.ThreadPoolExecutor(options.at_once) as pool:
        jobs = {pool.submit(measure, program, name, factor, run): (name, factor, run)
                for run in range(options.runs)
                for name, factor in [("", 1), *((name, factor) for name in names for factor in factors)]}
        for done in concurrent.futures.as_completed(jobs):
            name, factor, run = jobs[done]
            results[name, factor][run] = done.result()
    in_order = {which: [by_run[run] for run in sorted(by_run)] for which, by_run in results.items()}
    usual = in_order["", 1]
    for name in names:
        for factor in factors:
            found = differences(usual, in_order[name, factor])
            if found is None:
                print(f"{name} x{factor:g}: it does not work with that")
                continue
            better = sum(line.startswith("+") for line in found)
            print(f"{name} x{factor:g}: {overall(usual, in_order[name, factor])}, "
                  f"{len(found) - better} worse, {better} better")
            for line in found:
                print(f"    {line}")
        sys.stdout.flush()
    return 0


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter,
                                     usage=argparse.SUPPRESS)
    parser.add_argument("what", choices=["check", "try"])
    parser.add_argument("file", nargs="?")
    parser.add_argument("--only")
    parser.add_argument("--by", default="0.5,2")
    parser.add_argument("--runs", type=int, default=6)
    parser.add_argument("--at-once", type=int, default=1)
    parser.add_argument("--build")
    parser.add_argument("--program")
    options = parser.parse_args()
    if options.what == "try" and not (options.file or options.program):
        parser.error("Say in which file.")
    sys.exit(check() if options.what == "check" else try_numbers(options))


if __name__ == "__main__":
    main()
