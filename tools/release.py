#!/usr/bin/env python3
"""Make the version in CMakeLists.txt available to others, on macOS.

  tools/release.py           build, sign and check it, and stop there
  tools/release.py --publish the same, and publish it on GitHub

Every kapc that was installed from there then updates itself. It needs Qt from its own installer, a Developer ID
and the key for updates in the keychain, and once:

  xcrun notarytool store-credentials kapc --apple-id <mail> --team-id <team>
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build/publish"
OUT = BUILD / "out"
TOOLS = BUILD / "_deps/sparkle-src/bin"
PAGE = "https://github.com/willzeng274/kapc/releases"


def run(*command, **options):
    return subprocess.run([str(part) for part in command], check=True, cwd=ROOT, text=True, **options)


def output(*command):
    return run(*command, stdout=subprocess.PIPE).stdout.strip()


def identity():
    found = re.search(r'"(Developer ID Application: [^"]+)"', output("security", "find-identity", "-v", "-p", "codesigning"))
    if not found:
        sys.exit("There is no Developer ID in the keychain.")
    return found[1]


def qt():
    # The one of Homebrew only works where Homebrew is.
    versions = sorted(Path.home().glob("Qt/6.*/macos"), key=lambda path: [int(part) for part in path.parent.name.split(".")])
    if not versions:
        sys.exit("Install Qt with its own installer first, in ~/Qt.")
    return versions[-1]


def main():
    publishes = sys.argv[1:] == ["--publish"]
    if sys.argv[1:] and not publishes:
        sys.exit(__doc__)
    version = re.search(r"project\(kapc VERSION (\S+)", (ROOT / "CMakeLists.txt").read_text())[1]
    tag = f"v{version}"
    if publishes and output("git", "status", "--porcelain"):
        sys.exit("Commit everything first, so that the version is what is in the repository.")
    if tag in output("git", "tag").split():
        sys.exit(f"{tag} exists already. Change the version in CMakeLists.txt.")

    run("cmake", "--preset", "publish", f"-DKAPC_SIGN_AS={identity()}", f"-DCMAKE_PREFIX_PATH={qt()}")
    run("cmake", "--build", "--preset", "publish", "--target", "package")
    image = BUILD / f"kapc-{version}-Darwin.dmg"

    # Without this, macOS warns everyone who opens it for the first time.
    run("xcrun", "notarytool", "submit", image, "--keychain-profile", "kapc", "--wait")
    run("xcrun", "stapler", "staple", image)

    OUT.mkdir(exist_ok=True)
    for old in OUT.iterdir():
        old.unlink()
    ready = image.rename(OUT / f"kapc-{version}.dmg")
    run(TOOLS / "generate_appcast", "--account", "kapc", "--download-url-prefix", f"{PAGE}/download/{tag}/", OUT)
    print(f"{ready} is ready.")

    if publishes:
        run("git", "tag", "--sign", tag, "--message", tag)
        run("git", "push", "origin", "HEAD", tag)
        run("gh", "release", "create", tag, ready, OUT / "appcast.xml", "--title", version, "--generate-notes")


if __name__ == "__main__":
    main()
