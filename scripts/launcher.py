#!/usr/bin/env python3
"""Install, check and build the game from the player's own disc image.

    launcher.py status                 JSON: tools, game files, app
    launcher.py install ARCHIVE [--replace]
    launcher.py build
    launcher.py cleanup                after the game is in the launcher: delete the build files
    launcher.py remove                 delete the game files and build files (saves stay)

ARCHIVE is the US v1.5.0.5 CD as a .bin/.cue pair, an .iso, or a .7z/.zip
holding either. The game files are pulled out of the disc's InstallShield
cabinets and checked against game/assets.sha256 before anything is built.
Only the files the port reads are installed and checked; the movies are not
(the port never plays the intro or the ending, and the disc's copies are
broken). The Swift launcher (launcher/) runs this script and reads its
"@step", "@detail", "@ok" and "@fail" lines; everything else is log.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
BREW_PATHS = ["/opt/homebrew/opt/rustup/bin", "/opt/homebrew/opt/bison/bin", "/opt/homebrew/bin",
              "/usr/local/opt/rustup/bin", "/usr/local/opt/bison/bin", "/usr/local/bin",
              str(Path.home() / ".cargo" / "bin")]
# What the downloadable app asks players to install with Homebrew.
BREW_COMMAND = "brew install python cmake ninja rustup bison && rustup default stable"
# Two layouts. In the downloadable app this script sits in Contents/Resources
# beside kit/ (the toolkit source) and game/. Those are copied to the data
# folder and built from there (see sync_source), so moving or replacing the
# app never leaves the build caches pointing at a path that is gone. The
# Python packages, the install and the build go to the data folder too, and
# the build tools come from Homebrew. In a source checkout everything stays
# in the checkout as before.
BUNDLED = (HERE / "kit" / "tools" / "build.py").is_file() and (HERE / "game" / "game.toml").is_file()
if BUNDLED:
    # DFBHD_DATA_DIR moves the data folder elsewhere (for testing).
    ROOT = Path(os.environ.get("DFBHD_DATA_DIR") or Path.home() / "Library" / "Application Support" / "BHD Mac Port")
    SOURCE = ROOT / "source"
    KIT = SOURCE / "kit"
    GAME = SOURCE / "game"
    BUILD = ROOT / "build"
    INSTALL = ROOT / "install"
    VENV = ROOT / "python"
    REQUIREMENTS = [KIT / "tools" / "requirements.txt", KIT / "tools" / "recomp" / "texture-pack-requirements.txt"]
    # The game's settings and saves (game.toml profile_name). The launcher puts
    # the built game inside its own app; everything but SAVES and INSTALL is
    # build scratch, deleted once the game is in place (cmd_cleanup).
    SAVES = ROOT / "Saves"
    OLD_SAVES = ROOT.parent / "DFBHDRecomp"
    # Before v0.2 the app and its data folder were called "Black Hawk Down".
    # The disc files and saves move over; build scratch there is left behind
    # (its caches point at the old path) and the old folder goes if empty.
    OLD_ROOT = ROOT.parent / "Black Hawk Down"
    if not os.environ.get("DFBHD_DATA_DIR") and OLD_ROOT.is_dir() and not ROOT.exists():
        ROOT.mkdir(parents=True)
        for name in ("install", "Saves"):
            if (OLD_ROOT / name).exists():
                shutil.move(str(OLD_ROOT / name), str(ROOT / name))
        try:
            OLD_ROOT.rmdir()
        except OSError:
            pass
else:
    ROOT = HERE
    KIT = ROOT / "third_party" / "recomp-toolkit"
    GAME = ROOT / "game"
    BUILD = GAME / "build"
    # DFBHD_INSTALL_DIR moves the install elsewhere (for testing the launcher).
    INSTALL = Path(os.environ.get("DFBHD_INSTALL_DIR") or ROOT / "install")
    VENV = KIT / ".venv"
    REQUIREMENTS = [KIT / "requirements-dev.txt"]
    SAVES = OLD_SAVES = None
PYTHON = VENV / "bin" / "python"
# Read from the app itself: status runs before any copy exists.
MANIFEST = (HERE if BUNDLED else ROOT) / "game" / "assets.sha256"
WORK = BUILD / "launcher-work"
TOOLS = BUILD / "launcher-tools"
APP = BUILD / "DFBHDRecomp.app"
SECTOR_RAW, SECTOR = 2352, 2048
SYNC = b"\x00" + b"\xff" * 10 + b"\x00"
# Files written by the installer, not taken from the cabinets.
DISC_LETTER = b"D:"
# Every line of the last install or build, unfiltered (Details shows a short
# version). Opened by main() for those commands.
LOG_DIR = ROOT if BUNDLED else GAME / "analysis"
LOG_FILE = None


class Failure(Exception):
    pass


def env():
    e = dict(os.environ)
    e["PATH"] = ":".join(BREW_PATHS + [e.get("PATH") or "/usr/bin:/bin:/usr/sbin:/sbin"])
    e["RECOMP_BUILD_ROOT"] = str(BUILD)
    if BUNDLED:
        e["PYTHONDONTWRITEBYTECODE"] = "1"  # the app's own files stay untouched
    return e


def step(name, title):
    print(f"@step {name} {title}", flush=True)


def ok(name):
    print(f"@ok {name}", flush=True)


def log(text):
    print(text, flush=True)
    to_file(text)


def to_file(text):
    if LOG_FILE:
        LOG_FILE.write(text + "\n")
        LOG_FILE.flush()


# Tool output Details leaves out (it stays in the log file): build progress,
# which the progress line already shows, CMake's setup chatter, and the help
# text under a compiler warning (its first line is shown).
NOISE = re.compile(r"\[\d+/\d+\] |\s*(Compiling|Downloading|Downloaded|Collecting|Using cached"
                   r"|Requirement already satisfied|Fresh) |-- |\s*(\||-->|= |help:|note:|\d+\s*[|+-])|\s*$")
WORTH_SHOWING = re.compile(r"(warning|error)\b|^(built |Successfully installed"
                           r"|\s*Finished |\s*\d+ functions, )", re.IGNORECASE)


def shown_in_details(line):
    return not NOISE.match(line) and bool(WORTH_SHOWING.search(line))


def detail(text):
    """A short live line under the running step ("Compiling 361 of 509")."""
    print(f"@detail {text}", flush=True)


def tool_detail(line):
    """What a line of build, pip or cargo output says is happening, if anything."""
    m = re.match(r"\[(\d+)/(\d+)\] ", line)
    if m:
        return f"Compiling {m.group(1)} of {m.group(2)}"
    m = re.match(r"\s*Compiling ([\w-]+) v", line)
    if m:
        return f"Compiling Rust libraries ({m.group(1)})"
    if re.match(r"\s*(Downloading|Downloaded) (crates|[\w-]+ v)", line):
        return "Downloading Rust packages"
    m = re.match(r"Collecting ([\w.-]+)", line)
    if m:
        return f"Downloading {m.group(1)}"
    if line.startswith("Installing collected packages"):
        return "Installing the Python packages"
    if line.startswith("-- ") and ("Configuring" in line or "compiler identification" in line):
        return "Configuring the build"
    if "translation inputs unchanged" in line:
        return "Game code already translated"
    return None


def run(cmd, cwd=None, quiet=False, details=False):
    log("$ " + " ".join(str(c) for c in cmd))
    proc = subprocess.Popen([str(c) for c in cmd], cwd=cwd, env=env(), stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, errors="replace")
    tail = []
    shown = None
    for line in proc.stdout:
        line = line.rstrip("\n")
        tail = (tail + [line])[-40:]
        to_file(line)
        if not quiet and shown_in_details(line):
            print(line, flush=True)
        if details:
            text = tool_detail(line)
            if text and text != shown:
                detail(text)
                shown = text
    if proc.wait() != 0:
        # The end of the output says what went wrong: show it whole.
        print("--- last lines of output ---", flush=True)
        for line in tail:
            print(line, flush=True)
        raise Failure(f"{Path(str(cmd[0])).name} failed (exit {proc.returncode})")


def which(name):
    return shutil.which(name, path=env()["PATH"])


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def manifest():
    entries = []
    for line in MANIFEST.read_text().splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            digest, name = line.split(None, 1)
            entries.append((name.strip(), digest))
    return entries


def check_files(folder):
    """Return a list of problems with folder's game files; empty when they all match."""
    problems = []
    for name, digest in manifest():
        path = folder / name
        if not path.is_file():
            problems.append(f"missing {name}")
        elif sha256(path) != digest:
            problems.append(f"{name} does not match the expected v1.5.0.5 file")
    return problems


# ---------------------------------------------------------------------------
# status


def xcode_ok():
    if subprocess.run(["xcode-select", "-p"], capture_output=True).returncode != 0:
        return False
    return subprocess.run(["xcrun", "--find", "clang"], capture_output=True).returncode == 0


def version(cmd, index=-1):
    """The major and minor of `cmd --version`, or None when it is missing or broken."""
    path = which(cmd[0])
    if not path:
        return None
    try:
        out = subprocess.run([path] + cmd[1:], capture_output=True, text=True, env=env(), timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if out.returncode != 0:
        return None
    words = (out.stdout or out.stderr).split()
    try:
        major, minor = words[index].split(".")[:2]
        return int(major), int("".join(c for c in minor if c.isdigit()) or 0)
    except (IndexError, ValueError):
        return None


def brew_python():
    """A Python 3.11 or later for the toolkit (macOS's own is 3.9)."""
    for name in ("python3.14", "python3.13", "python3.12", "python3.11", "python3"):
        v = version([name, "--version"])
        if v and v >= (3, 11):
            return which(name)
    return None


def tool_status():
    tools = {"xcode": xcode_ok()}
    tools["python"] = PYTHON.is_file() or bool(brew_python())
    tools["cmake"] = bool(version(["cmake", "--version"], 2))
    tools["ninja"] = bool(version(["ninja", "--version"]))
    tools["rust"] = bool(version(["cargo", "--version"], 1))
    bison = version(["bison", "--version"], 3)
    tools["bison"] = bool(bison and bison >= (3, 0))
    if not BUNDLED:
        tools["toolkit"] = (KIT / "tools" / "build.py").is_file()
    return tools


def cmd_status(_args):
    files = "missing"
    if INSTALL.is_dir():
        files = "ok" if not check_files(INSTALL) else "mismatch"
    print(json.dumps({"tools": tool_status(), "files": files, "app": APP.is_dir(),
                      "root": str(ROOT), "app_path": str(APP), "bundled": BUNDLED,
                      "saves": str(SAVES) if SAVES else None,
                      # For the setup sheet: what installs the build tools.
                      "helpers": {"brew": bool(which("brew")), "rustup": bool(which("rustup"))}}))


# ---------------------------------------------------------------------------
# install


def unpack(archive, into):
    """Return the disc image inside archive: a .bin (raw sectors) or an .iso."""
    suffix = archive.suffix.lower()
    if suffix in (".bin", ".iso", ".img"):
        return archive
    if suffix == ".cue":
        for line in archive.read_text(errors="replace").splitlines():
            if line.strip().upper().startswith("FILE"):
                name = line.split('"')[1] if '"' in line else line.split()[1]
                image = archive.parent / name
                if image.is_file():
                    return image
        raise Failure(f"the .cue file names no image found beside it")
    into.mkdir(parents=True)
    run(["bsdtar", "-xf", archive, "-C", into])
    images = [p for p in into.rglob("*") if p.suffix.lower() in (".bin", ".iso", ".img") and p.is_file()]
    if not images:
        raise Failure("the archive holds no .bin or .iso disc image")
    return max(images, key=lambda p: p.stat().st_size)


class Disc:
    """Read files from an ISO 9660 disc image, raw MODE1/2352 sectors or plain
    2048-byte sectors. The v1.5.0.5 disc lists its movies with extents past the
    end of the image, which macOS's bsdtar refuses, so only the needed
    directory is walked here."""

    def __init__(self, path):
        self.f = open(path, "rb")
        head = self.f.read(16)
        self.raw = head[:12] == SYNC and path.stat().st_size % SECTOR_RAW == 0
        pvd = self.sector(16)
        if pvd[1:6] != b"CD001":
            raise Failure("this is not a CD image (no ISO 9660 volume)")
        self.root = pvd[156:156 + 34]

    def sector(self, lba, count=1):
        out = bytearray()
        for i in range(count):
            if self.raw:
                self.f.seek((lba + i) * SECTOR_RAW)
                data = self.f.read(SECTOR_RAW)
                if len(data) < SECTOR_RAW or data[15] != 1:
                    raise Failure(f"sector {lba + i} is not MODE1 data")
                out += data[16:16 + SECTOR]
            else:
                self.f.seek((lba + i) * SECTOR)
                out += self.f.read(SECTOR)
        return bytes(out)

    @staticmethod
    def extent(record):
        return int.from_bytes(record[2:6], "little"), int.from_bytes(record[10:14], "little")

    def entries(self, record):
        lba, size = self.extent(record)
        data = self.sector(lba, (size + SECTOR - 1) // SECTOR)
        pos = 0
        while pos < size:
            n = data[pos]
            if n == 0:  # records never span sectors; skip to the next one
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            rec = data[pos:pos + n]
            name = rec[33:33 + rec[32]].decode("ascii", "replace").split(";")[0].rstrip(".")
            if name not in ("\x00", "\x01"):
                yield name.lower(), rec, bool(rec[25] & 2)
            pos += n

    def find(self, path):
        record = self.root
        for part in path.lower().split("/"):
            for name, rec, _ in self.entries(record):
                if name == part:
                    record = rec
                    break
            else:
                return None
        return record

    def extract(self, path, dest):
        record = self.find(path)
        if record is None:
            return False
        lba, size = self.extent(record)
        with open(dest, "wb") as out:
            done = 0
            while done < size:
                chunk = min(size - done, 256 * SECTOR)
                out.write(self.sector(lba + done // SECTOR, (chunk + SECTOR - 1) // SECTOR)[:chunk])
                done += chunk
        return True


def unshield_library():
    """libunshield, built once from the toolkit's copy, bound with ctypes. This
    runs under macOS's own Python 3.9, so it does not import the toolkit."""
    import ctypes
    lib = TOOLS / "unshield" / "lib" / "libunshield.dylib"
    if not lib.is_file():
        cmake = which("cmake")
        if not cmake:
            raise Failure("CMake is missing; install it with Homebrew: brew install cmake")
        build = TOOLS / "unshield"
        run([cmake, "-S", KIT / "third_party" / "unshield", "-B", build, "-DCMAKE_BUILD_TYPE=Release",
             "-DBUILD_STATIC=OFF"], quiet=True)
        run([cmake, "--build", build, "-j", "8", "--target", "libunshield"], quiet=True)
        if not lib.is_file():
            raise Failure("libunshield did not build")
    u = ctypes.CDLL(str(lib))
    for name, result, args in (
            ("open", ctypes.c_void_p, [ctypes.c_char_p]),
            ("close", None, [ctypes.c_void_p]),
            ("set_log_level", None, [ctypes.c_int]),
            ("file_count", ctypes.c_int, [ctypes.c_void_p]),
            ("file_name", ctypes.c_char_p, [ctypes.c_void_p, ctypes.c_int]),
            ("file_is_valid", ctypes.c_bool, [ctypes.c_void_p, ctypes.c_int]),
            ("file_save", ctypes.c_bool, [ctypes.c_void_p, ctypes.c_int, ctypes.c_char_p])):
        f = getattr(u, "unshield_" + name)
        f.restype, f.argtypes = result, args
    u.unshield_set_log_level(0)
    return u


def extract_cabinets(cabinet, wanted, into):
    """Save every cabinet file whose name is in wanted (lower case); return
    {name: [paths]}. A name can sit in several file groups; the hash check
    picks the right copy."""
    lib = unshield_library()
    handle = lib.unshield_open(os.fsencode(cabinet))
    if not handle:
        raise Failure("the disc's InstallShield cabinets could not be opened")
    found = {}
    try:
        for i in range(lib.unshield_file_count(handle)):
            if not lib.unshield_file_is_valid(handle, i):
                continue
            name = (lib.unshield_file_name(handle, i) or b"").decode("latin-1")
            if name.lower() not in wanted:
                continue
            target = into / str(i) / name
            target.parent.mkdir(parents=True)
            if not lib.unshield_file_save(handle, i, os.fsencode(target)):
                raise Failure(f"could not extract {name} from the cabinets")
            found.setdefault(name.lower(), []).append(target)
    finally:
        lib.unshield_close(handle)
    return found


def sync_source():
    """Copy the app's kit/ and game/ to the data folder when they differ from
    the last copy (package.py stamps them in source.stamp)."""
    if not BUNDLED:
        return
    stamp = (HERE / "source.stamp").read_text().strip() if (HERE / "source.stamp").is_file() else "unstamped"
    mark = SOURCE / ".stamp"
    if mark.is_file() and mark.read_text().strip() == stamp and stamp != "unstamped":
        return
    step("source", "Copying the build files")
    temp = ROOT / "source.new"
    shutil.rmtree(temp, ignore_errors=True)
    for name in ("kit", "game"):
        shutil.copytree(HERE / name, temp / name)
    for path in [temp, *temp.rglob("*")]:  # the app's files are read-only
        if not path.is_symlink():
            path.chmod(path.stat().st_mode | 0o200)
    (temp / ".stamp").write_text(stamp + "\n")
    shutil.rmtree(SOURCE, ignore_errors=True)
    temp.rename(SOURCE)
    ok("source")


def forget_moved_source():
    """CMake refuses a build folder made from another source folder (an app
    from before the source copy, or a moved checkout): drop that folder."""
    for cache in (BUILD / "cmake").glob("*/CMakeCache.txt"):
        for line in cache.read_text(errors="replace").splitlines():
            if line.startswith("CMAKE_HOME_DIRECTORY:INTERNAL="):
                if Path(line.split("=", 1)[1]).resolve() != KIT.resolve():
                    log(f"{cache.parent.name}: made from {line.split('=', 1)[1]}; starting it afresh")
                    shutil.rmtree(cache.parent)
                break


def ensure_venv():
    """The toolkit's Python packages, in a venv made from Homebrew's Python."""
    if PYTHON.is_file():
        return
    step("venv", "Setting up the toolkit's Python tools")
    base = brew_python()
    if not base:
        raise Failure("Python 3.11 or later is missing; install it with Homebrew: brew install python")
    run([base, "-m", "venv", VENV])
    try:
        cmd = [PYTHON, "-m", "pip", "install", "--disable-pip-version-check"]
        for r in REQUIREMENTS:
            cmd += ["-r", r]
        run(cmd, details=True)
    except Failure:
        shutil.rmtree(VENV, ignore_errors=True)
        raise
    ok("venv")


def cmd_install(args):
    archive = Path(args.archive).expanduser().resolve()
    if not archive.is_file():
        raise Failure(f"{archive} was not found")
    if INSTALL.exists() and any(INSTALL.iterdir()) and not args.replace:
        raise Failure("the game is already installed; choose Replace to install again")
    ROOT.mkdir(parents=True, exist_ok=True)
    sync_source()
    shutil.rmtree(WORK, ignore_errors=True)
    WORK.mkdir(parents=True)
    try:
        step("unpack", "Unpacking the archive")
        image = unpack(archive, WORK / "unpacked")
        ok("unpack")

        step("disc", "Reading the disc image")
        disc = WORK / "disc"
        disc.mkdir()
        reader = Disc(image)
        found = {}
        for name in ("data1.hdr", "data1.cab", "data2.cab", "CC.BIN"):
            found[name.lower()] = disc / name
            if not reader.extract("DFBHD/" + name, disc / name):
                raise Failure("this disc has no Delta Force: Black Hawk Down installer (DFBHD/data1.hdr)")
        reader.f.close()
        shutil.rmtree(WORK / "unpacked", ignore_errors=True)
        ok("disc")

        step("cabinets", "Extracting the game files")
        wanted = {name.lower() for name, _ in manifest() if not name.startswith("dfbhd/")}
        copies = extract_cabinets(found["data1.cab"], wanted, WORK / "cabinets")
        ok("cabinets")

        step("verify", "Checking the game files")
        staged = WORK / "install"
        (staged / "dfbhd").mkdir(parents=True)
        for name, digest in manifest():
            if name.startswith("dfbhd/"):
                continue
            candidates = copies.get(name.lower(), [])
            match = next((p for p in candidates if sha256(p) == digest), candidates[0] if candidates else None)
            if match:
                shutil.copy2(match, staged / name)
        shutil.copy2(found["cc.bin"], staged / "dfbhd" / "CC.BIN")
        (staged / "assets.cd").write_bytes(DISC_LETTER)
        (staged / "_VIDTEST.TXT").write_bytes(b"")
        problems = check_files(staged)
        for p in problems:
            log("  " + p)
        if problems:
            raise Failure("these files are not the supported US v1.5.0.5 game files")
        log(f"all {len(manifest())} game files match")
        ok("verify")

        step("place", "Installing the game files")
        INSTALL.parent.mkdir(parents=True, exist_ok=True)
        if INSTALL.exists() or INSTALL.is_symlink():
            # Saves, profiles and settings live beside the game files: carry
            # every file over that the new install does not provide itself.
            kept = 0
            for path in sorted(INSTALL.resolve().rglob("*")):
                rel = path.relative_to(INSTALL.resolve())
                if path.is_file() and not (staged / rel).exists():
                    (staged / rel).parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(path, staged / rel)
                    kept += 1
            if kept:
                log(f"kept {kept} files from the previous install (saves and settings)")
            # No backup: the disc can always install the game files again.
            if INSTALL.is_symlink():
                INSTALL.unlink()
            else:
                shutil.rmtree(INSTALL)
        shutil.move(str(staged), str(INSTALL))
        ok("place")
    finally:
        shutil.rmtree(WORK, ignore_errors=True)


# ---------------------------------------------------------------------------
# build


def cmd_build(_args):
    step("check", "Checking the tools and game files")
    tools = tool_status()
    missing = [n for n, good in tools.items() if not good]
    if missing:
        hint = f" (Homebrew: {BREW_COMMAND})" if BUNDLED else ""
        raise Failure("missing build tools: " + ", ".join(missing) + hint)
    if check_files(INSTALL):
        raise Failure("the game files are missing or do not match; install them first")
    ok("check")
    sync_source()
    forget_moved_source()
    ensure_venv()
    step("link", "Linking the game files")
    link = BUILD / "original"
    if link.is_symlink() and link.resolve() != INSTALL.resolve():
        link.unlink()
    try:
        run([PYTHON, KIT / "tools" / "setup.py", "--game-dir", GAME, "--install", INSTALL])
    except Failure:
        raise Failure("linking the game files failed; see Details")
    ok("link")
    step("build", "Recompiling the game (this takes several minutes)")
    detail("Translating the game code")
    try:
        run([PYTHON, KIT / "tools" / "build.py", "--game-dir", GAME, "--regenerate", "--target", "app"],
            cwd=KIT, details=True)
    except Failure:
        raise Failure("the game build failed; Details has the compiler output")
    ok("build")
    if BUNDLED:
        point_saves_at_install()


def point_saves_at_install():
    """The built game finds dfbhd.exe through game-path.txt in its profile
    folder (the build's own link to it is deleted with the build). Saves from
    before the profile moved come along."""
    if not SAVES.exists() and OLD_SAVES.is_dir():
        shutil.move(str(OLD_SAVES), str(SAVES))
        log(f"moved the saves from {OLD_SAVES} to {SAVES}")
    SAVES.mkdir(parents=True, exist_ok=True)
    (SAVES / "game-path.txt").write_text(str(INSTALL / "dfbhd.exe") + "\n")


def delete(*paths):
    for path in paths:
        if path.is_symlink() or path.is_file():
            path.unlink()
        elif path.exists():
            detail(f"Deleting {path.name}")
            shutil.rmtree(path)


def cmd_cleanup(_args):
    """After the launcher has moved the game into itself: only the saves and
    the game files stay."""
    step("cleanup", "Clearing out the build files")
    if BUNDLED:
        delete(BUILD, VENV, SOURCE)
    ok("cleanup")


def cmd_remove(_args):
    step("remove", "Removing the game files")
    if not BUNDLED:
        raise Failure("remove is for the downloadable app; a checkout keeps its files")
    delete(INSTALL, BUILD, VENV, SOURCE)
    ok("remove")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("status")
    p = sub.add_parser("install")
    p.add_argument("archive")
    p.add_argument("--replace", action="store_true", help="replace an existing install (saves are kept)")
    sub.add_parser("build")
    sub.add_parser("cleanup", help="delete the build files once the game is in the launcher")
    sub.add_parser("remove", help="delete the game files and build files; saves stay")
    args = parser.parse_args()
    global LOG_FILE
    if args.command in ("install", "build"):
        LOG_DIR.mkdir(parents=True, exist_ok=True)
        path = LOG_DIR / f"last-{args.command}.log"
        LOG_FILE = path.open("w")
        print(f"Full output: {path}", flush=True)
    try:
        {"status": cmd_status, "install": cmd_install, "build": cmd_build,
         "cleanup": cmd_cleanup, "remove": cmd_remove}[args.command](args)
    except Failure as e:
        to_file(f"failed: {e}")
        print(f"@fail {e}", flush=True)
        sys.exit(1)
    except Exception as e:  # a bug or a vanished file: say what, not a traceback
        import traceback
        traceback.print_exc(file=sys.stdout)
        print(f"@fail unexpected error: {type(e).__name__}: {e}", flush=True)
        sys.exit(1)


if __name__ == "__main__":
    main()
