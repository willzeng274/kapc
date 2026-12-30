#!/usr/bin/env python3
"""Make the version in CMakeLists.txt available to others. Run it on a Mac.

  tools/release.py                  build, sign and check it, and stop there
  tools/release.py --beta           a beta, with the next number behind the version
  tools/release.py --publish NOTES  either of them, and publish it on GitHub

NOTES is a Markdown file with what changed, for the people who use kapc. The steps to install it
are added. Everyone who has a beta gets the next one within an hour or so.

It takes the packages for Linux from build/packages, where tools/linux.Dockerfile puts them. With
--build-arg BETA=<number> they are for that beta.

It needs Qt from its own installer with the part for LLVM-MinGW, Zig and Wine, and in the keychain
a Developer ID and the key for updates. macOS only opens what Apple has checked without a warning.
For that, once:

  xcrun notarytool store-credentials kapc --apple-id <mail> --team-id <team>
"""
import argparse
import base64
import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAC = ROOT / "build/publish"
WINDOWS = ROOT / "build/publish-windows"
OUT = ROOT / "build/out"
SPARKLE = MAC / "_deps/sparkle-src/bin"
PAGE = "https://github.com/willzeng274/kapc/releases"

INSTALL = {
    "windows-x64": "**Windows (x64):** Download `{file}`, extract it, and run `bin\\kapc.exe`.",
    "macos": "**macOS (Apple silicon):** Download `{file}`, open it, and drag kapc to Applications.",
    "linux-x64": "**Debian/Ubuntu (x64):** Download `{file}` and run `sudo apt install ./{file}`.",
    "linux-arm64": "**Debian/Ubuntu (arm64):** Download `{file}` and run `sudo apt install ./{file}`.",
}
NOT_CHECKED = """
This build is not notarized by Apple. If macOS blocks it, go to System Settings > Privacy & Security \
and click **Open Anyway**."""


def run(*command, **options):
    return subprocess.run([str(part) for part in command], check=True, cwd=ROOT, text=True, **options)


def output(*command):
    return run(*command, stdout=subprocess.PIPE).stdout.strip()


def works(*command):
    return subprocess.run([str(part) for part in command], cwd=ROOT, capture_output=True).returncode == 0


def next_beta():
    # The number has to rise with each one, or nobody gets it.
    run("git", "fetch", "--tags", "--quiet")
    numbers = [int(tag.rpartition(".")[2]) for tag in output("git", "tag", "--list", "v*-beta.*").splitlines()]
    return str(max(numbers, default=0) + 1)


def identity():
    found = re.search(r'"(Developer ID Application: [^"]+)"', output("security", "find-identity", "-v", "-p", "codesigning"))
    if not found:
        sys.exit("There is no Developer ID in the keychain.")
    return found[1]


def qt():
    # The one of Homebrew only works where Homebrew is.
    versions = sorted(Path.home().glob("Qt/6.*"), key=lambda path: [int(part) for part in path.name.split(".")])
    if not versions:
        sys.exit("Install Qt with its own installer first, in ~/Qt.")
    return versions[-1]


def check_by_apple(*files):
    if not works("xcrun", "notarytool", "history", "--keychain-profile", "kapc"):
        print("Apple does not check this version, so macOS will warn whoever opens it.")
        return False
    for file in files:
        run("xcrun", "notarytool", "submit", file, "--keychain-profile", "kapc", "--wait")
        if file.suffix == ".dmg":
            run("xcrun", "stapler", "staple", file)
    return True


def build_mac(version, beta):
    """The image with kapc, and kaplet alone. Also whether Apple checked them."""
    run("cmake", "--preset", "publish", f"-DKAPC_BETA={beta}", f"-DKAPC_SIGN_AS={identity()}", f"-DCMAKE_PREFIX_PATH={qt() / 'macos'}")
    run("cmake", "--build", "--preset", "publish", "--target", "package", "package-kaplet")
    image = (MAC / f"kapc-{version}-Darwin.dmg").rename(OUT / f"kapc-{version}.dmg")
    kaplet = (MAC / f"kaplet-{version}.zip").rename(OUT / f"kaplet-{version}-macos-arm64.zip")
    return image, kaplet, check_by_apple(image, kaplet)


def build_windows(version, beta=""):
    run("cmake", "--preset", "publish-windows", f"-DKAPC_BETA={beta}", f"-DCMAKE_PREFIX_PATH={qt() / 'llvm-mingw_64'}", f"-DQT_HOST_PATH={qt() / 'macos'}")
    run("cmake", "--build", "--preset", "publish-windows", "--target", "package")
    return (WINDOWS / f"kapc-{version}-win64.zip").rename(OUT / f"kapc-{version}-windows-x64.zip")


def linux_packages(version):
    for machine, kind in ("arm64", "linux-arm64"), ("amd64", "linux-x64"):
        package = ROOT / f"build/packages/kapc_{version}_{machine}.deb"
        if package.exists():
            target = OUT / f"kapc-{version}-{kind}.deb"
            target.write_bytes(package.read_bytes())
            yield kind, target
        else:
            print(f"There is no {package.name}, so this version is not for {kind}.")


def write_appcast(image, tag):
    """What kapc on macOS reads. The tool takes everything in a folder for the same app."""
    with tempfile.TemporaryDirectory() as folder:
        shutil.copy2(image, folder)
        run(SPARKLE / "generate_appcast", "--account", "kapc", "--download-url-prefix", f"{PAGE}/download/{tag}/", folder)
        shutil.copy2(Path(folder, "appcast.xml"), OUT)


def write_list(version, files):
    """What `kaplet update` reads. See readRelease in kaplet/update.hpp."""
    lines = [version, *(f"{kind} {file.name} {hashlib.blake2b(file.read_bytes()).hexdigest()}" for kind, file in files.items())]
    path = OUT / "versions.txt"
    path.write_text("\n".join(lines) + "\n")
    signature = output(SPARKLE / "sign_update", "--account", "kapc", "-p", path)
    (OUT / "versions.txt.sig").write_bytes(base64.b64decode(signature))


def write_notes(changes, files, is_checked):
    steps = [f"- {text.format(file=files[kind].name)}" for kind, text in INSTALL.items() if kind in files]
    return "\n".join([
        changes.strip(), "", "## Installation", "", *steps, *([] if is_checked else [NOT_CHECKED]), "",
        "Already on a beta? kapc downloads updates automatically. Click **Restart to update** when it appears.",
    ])


def remove_old_betas():
    """The last few are enough, in case the newest has a mistake."""
    kept = 5
    releases = json.loads(output("gh", "release", "list", "--limit", 100, "--json", "tagName,createdAt"))
    betas = sorted((each for each in releases if "-beta." in each["tagName"]), key=lambda each: each["createdAt"])
    for each in betas[:-kept]:
        run("gh", "release", "delete", each["tagName"], "--cleanup-tag", "--yes")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--beta", action="store_true")
    parser.add_argument("--publish", metavar="NOTES", type=Path)
    wishes = parser.parse_args()
    changes = wishes.publish.read_text() if wishes.publish else ""
    version = re.search(r"project\(kapc VERSION (\S+)", (ROOT / "CMakeLists.txt").read_text())[1]
    beta = next_beta() if wishes.beta else ""
    tag = f"v{version}-beta.{beta}" if beta else f"v{version}"
    version = f"{version}.{beta}" if beta else version
    if wishes.publish and output("git", "status", "--porcelain"):
        sys.exit("Commit everything first, so that the version is what is in the repository.")
    if tag in output("git", "tag").split():
        sys.exit(f"{tag} exists already.")

    OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.iterdir():
        old.unlink()
    image, kaplet, is_checked = build_mac(version, beta)
    write_appcast(image, tag)
    files = {"macos-arm64": kaplet, "windows-x64": build_windows(version, beta), **dict(linux_packages(version))}
    write_list(version, files)
    print(f"{version} is ready in {OUT}, for {', '.join(files)}.")

    if wishes.publish:
        run("git", "tag", "--sign", tag, "--message", tag)
        run("git", "push", "origin", "HEAD", tag)
        notes = write_notes(changes, {"macos": image, **files}, is_checked)
        # Not marked as a pre-release, because the programs look at the latest one, also for a beta.
        run("gh", "release", "create", tag, *sorted(OUT.iterdir()), "--title", tag, "--latest", "--notes", notes)
        remove_old_betas()


if __name__ == "__main__":
    main()
