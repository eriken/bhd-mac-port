#!/usr/bin/env python3
"""Make the downloadable launcher: one small app that installs and builds the
game on the player's Mac.

    launcher/package.py [--sign IDENTITY] [--notarize PROFILE] [--no-dmg]

Players need Apple's Command Line Tools and, from Homebrew, the tools listed
in scripts/launcher.py (BREW_COMMAND): Python 3.11+, CMake, Ninja, Rust and
Bison. The app holds no game files, no translated game code and no prebuilt
binaries besides itself. What goes into Contents/Resources:

    kit/      the toolkit source (third_party/recomp-toolkit, tracked files,
              without the parts of other games)
    game/     game.toml, assets.sha256, the code map and native/
    scripts/  launcher.py

Outputs go to launcher/build/: the app, and "BHD Mac Port.dmg". With
--sign the app and the DMG are signed with that Developer ID; with
--notarize the DMG is sent to Apple's notary service (a notarytool keychain
profile, see `xcrun notarytool store-credentials`) and stapled.
"""

import argparse
import hashlib
import os
import shutil
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
KIT = ROOT / "third_party" / "recomp-toolkit"
GAME = ROOT / "game"
# DFBHD_PACKAGE_OUT puts the app elsewhere (for testing while one runs).
OUT = Path(os.environ.get("DFBHD_PACKAGE_OUT") or HERE / "build")
NAME = "BHD Mac Port"
APP = OUT / f"{NAME}.app"
DMG = OUT / f"{NAME}.dmg"
# What of game/ the build reads.
GAME_FILES = ["game.toml", "assets.sha256", "metadata", "native"]


def run(*cmd, **kw):
    print("$ " + " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def kit_files():
    """The toolkit's tracked files, minus what only other games use: their
    folders (the stub stays, the kit's own builds use it) and the MIDI sound
    fonts (game.toml has midi = false)."""
    names = subprocess.check_output(["git", "ls-files", "-z"], cwd=KIT).decode().split("\0")
    skip = ("third_party/soundfonts/",)
    for name in filter(None, names):
        parts = name.split("/")
        if name.startswith(skip) or (parts[0] == "games" and len(parts) > 2 and parts[1] != "stub"):
            continue
        if (KIT / name).is_file() and not (KIT / name).is_symlink():
            yield name


def assemble():
    run("zsh", HERE / "build-app.sh", "--bundle")
    resources = APP / "Contents" / "Resources"
    for name in kit_files():
        target = resources / "kit" / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(KIT / name, target)
    for name in GAME_FILES:
        source, target = GAME / name, resources / "game" / name
        target.parent.mkdir(parents=True, exist_ok=True)
        if source.is_dir():
            shutil.copytree(source, target, ignore=shutil.ignore_patterns(".DS_Store"))
        else:
            shutil.copy2(source, target)
    (resources / "scripts").mkdir()
    shutil.copy2(ROOT / "scripts" / "launcher.py", resources / "scripts" / "launcher.py")
    # launcher.py copies kit/ and game/ to the data folder when this changes.
    digest = hashlib.sha256()
    for name in ("kit", "game"):
        for path in sorted((resources / name).rglob("*")):
            if path.is_file():
                digest.update(path.relative_to(resources).as_posix().encode() + b"\0" + path.read_bytes())
    (resources / "source.stamp").write_text(digest.hexdigest() + "\n")


def sign(identity):
    """Sign any Mach-O files first, then the app (the toolkit's helper)."""
    import sys
    sys.path.insert(0, str(KIT / "tools"))
    from sign_macos import sign_bundle
    sign_bundle(APP, identity)


def make_dmg(identity):
    DMG.unlink(missing_ok=True)
    stage = OUT / "dmg"
    shutil.rmtree(stage, ignore_errors=True)
    stage.mkdir()
    run("ditto", APP, stage / APP.name)
    (stage / "Applications").symlink_to("/Applications")
    run("hdiutil", "create", "-volname", NAME, "-srcfolder", stage, "-fs", "APFS",
        "-format", "ULMO", "-ov", DMG)
    shutil.rmtree(stage)
    if identity != "-":
        run("codesign", "--force", "--sign", identity, "--timestamp", DMG)


def notarize(profile):
    # DFBHD_KEYCHAIN: a keychain other than the login one holds the profile (CI).
    keychain = os.environ.get("DFBHD_KEYCHAIN")
    run("xcrun", "notarytool", "submit", DMG, "--keychain-profile", profile, "--wait",
        *(["--keychain", keychain] if keychain else []))
    run("xcrun", "stapler", "staple", DMG)
    run("spctl", "--assess", "--type", "open", "--context", "context:primary-signature", "-v", DMG)


def size(path):
    return sum(p.stat().st_size for p in path.rglob("*") if p.is_file() and not p.is_symlink())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sign", default="-", help='codesign identity ("-" = ad hoc)')
    parser.add_argument("--notarize", metavar="PROFILE", help="notarytool keychain profile")
    parser.add_argument("--no-dmg", action="store_true", help="stop after the app")
    args = parser.parse_args()
    if args.notarize and args.sign == "-":
        parser.error("--notarize needs --sign with a Developer ID")
    if subprocess.run(["git", "status", "--porcelain"], cwd=KIT, capture_output=True, text=True).stdout:
        print("warning: the toolkit has uncommitted changes; they go into the app", flush=True)
    assemble()
    sign(args.sign)
    if not args.no_dmg:
        make_dmg(args.sign)
        if args.notarize:
            notarize(args.notarize)
    print(f"app: {APP} ({size(APP) / 1048576:.1f} MiB)")
    if DMG.is_file():
        print(f"dmg: {DMG} ({DMG.stat().st_size / 1048576:.1f} MiB)")


if __name__ == "__main__":
    main()
