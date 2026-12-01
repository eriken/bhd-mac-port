# How it works

This is the technical side of the BHD Mac Port, for readers who want to know
what happens under the hood. If you only want to play, the [README](../README.md) is all
you need. The detailed working log, with addresses and dead ends, is
[PORTING-NOTES.md](PORTING-NOTES.md).

## Static recompilation, briefly

`dfbhd.exe` is 32-bit x86 machine code written for Windows and Direct3D 8. Apple silicon
Macs run ARM code and have neither Windows nor Direct3D. There are three usual ways
around that:

- **Emulate or translate at run time** (Rosetta, Wine, CrossOver). Rosetta's general
  support is being phased out, and 32-bit Windows games need extra layers on top.
- **Rewrite the game from source.** The source isn't available.
- **Static recompilation**, the approach used here. The program is translated ahead of
  time, function by function, from x86 into C++. That C++ is compiled into a normal
  ARM64 Mac app and linked against replacements for the Windows pieces it calls.

The work is done by [recomp-toolkit](https://github.com/wraitii/recomp-toolkit), which
provides:

- **a translator** (in Rust) that turns x86 functions into C++. Each function works on an
  emulated CPU state (registers, flags) and a flat 32-bit memory that holds the game's
  own data, just as on Windows;
- **a runtime** that implements the Windows API the game calls (files, threads, timers,
  windows, the registry) on top of macOS;
- **a Direct3D 8 implementation** on wgpu, which runs on Metal on a Mac, plus
  DirectSound, DirectInput and Bink video, using SDL for the window, input and audio.

The translator can't find every piece of code on its own: in a compiled program, code and
data look alike. So it reads a **code map** listing every function's start and the jump
tables. For this game the map comes from [Ghidra](https://ghidra-sre.org/), the
reverse-engineering suite: our script `game/ghidra_scripts/ExportCodeMap.java` exports
its analysis in the toolkit's format. The result is about 8,300 functions, all translated
except one that turned out to be part of a jump table, not code.

## Your copy, built on your Mac

No game code or game files are in this repository or in the download. The launcher:

1. reads your disc image directly (ISO 9660, raw 2352-byte sectors or plain 2048);
2. pulls the game out of the InstallShield cabinets on the disc;
3. checks every file against `game/assets.sha256`;
4. runs the toolkit to translate `dfbhd.exe` and compile the result, using the build tools
   you installed with Homebrew;
5. moves the finished game app inside itself and deletes the build files.

Building on your own Mac keeps the project free of anyone's copyrighted code, and the
checksums make sure everyone builds from exactly the same game.

The launcher is a small SwiftUI app (`launcher/`). It runs a Python helper,
`scripts/launcher.py`, that does the installing and building and reports progress back
line by line. Releases are built, signed and notarized by a GitHub Action
(`.github/workflows/launcher-dmg.yml`).

## What this game needed

A recompiled game runs only as well as its pieces of Windows are reimplemented. Black Hawk
Down needed changes in two places:

- **the toolkit**, for things any game could use. These live on a fork and are offered
  upstream;
- **this repository**, for things only this game needs: hand-written native replacements
  for a few of its functions in `game/native/`, hooked in through `game/game.toml`.

### Toolkit fixes

- **Self-modifying code.** The game's sound mixer patches its own instructions per channel
  and "returns" into addresses it pushed itself. The translator had treated each of those
  as a nested call and overflowed the stack, so they now become plain jumps. A `JMP $+0`,
  used to flush the CPU's prefetch after code is patched, now translates to nothing.
- **Direct3D 8 gaps.** The terrain uses lighting with no normals, which D3D lights with
  only ambient and emissive light. Other gaps filled in: indexed triangle strips (which
  had been drawn as lines), pixel-shader co-issue, several vertex formats, fog under
  multiply blends, and gamma ramps.
- **Windows API gaps.** Old `_lopen`-style file calls, a fake CD-ROM drive with the
  right volume label, DirectPlay calls that decline politely (so the game's DirectX 8.1
  check passes), and stubs for the online-play DLLs.
- **Timing and focus.** The music feeder runs from a Windows multimedia timer. Missed
  focus events and long loads let the play position overtake the write position, which
  made the music skip or loop. Timers now also fire during loads, and focus is resynced.
- **Mouse look.** The game reads the mouse as window messages and re-centers the cursor
  every frame. The toolkit now captures the pointer for games like that.
- **Saves location.** A `profile_name` setting puts saves in
  `Application Support/BHD Mac Port/Saves`.

### Native replacements in this repository

| File | What it does |
|------|--------------|
| `mixer.cpp` | The self-modifying MMX sound mixer, rewritten in C++. It reads the operands the game patched into its own code bytes. |
| `sound_timer.cpp` | Keeps music streaming while the window is in the background, and avoids a silent gap when the sound engine restarts. |
| `disc.cpp` | Answers the game's disc check (which looks for a 300 MB intro movie on a disc labelled DFBHD) from the launcher's own checksum check of your disc files, since the port installs no movies. Skips the intro and ending movies. |
| `video_options.cpp` | Cuts the video options down to Resolution, Difficulty and Gamma. Resolutions fit modern screens, and settings that crash the renderer or need anti-aliasing are fixed at safe values. |
| `controls.cpp` | Merges the Keyboard and Mouse remap tabs into one Controls list and leaves out actions the port doesn't use. |
| `player.cpp` | One fixed player profile, with no intro cinematic or credits toggles. |

These change menu text and game behaviour in memory at run time. The game files on disk
are never modified.

## Known gaps

- **Skinned meshes** (models animated with vertex blending) and **cube-map reflections**
  are skipped by the renderer, with a warning.
- Pixel shaders using `texm3x2pad` are refused; the game falls back on its own.
- Some code paths use AMD 3DNow! instructions, which run through a slower fallback.
  Making the game think it's on an Intel CPU should avoid them.
- **Multiplayer** is out of scope: the toolkit has no networking.
- Testing has focused on the first mission, so other missions may hit new renderer gaps.
  Running with `RECOMP_D3D8_SURVEY=1` lists them in one run instead of stopping at the
  first.

## Building from source

The launcher can also run from a checkout of this repository, using that checkout instead
of Application Support: it installs your disc image into `install/` and builds in
`game/build/`. You need the same Homebrew tools. The code map is committed in
`game/metadata/`, so Ghidra is only needed to regenerate it.

```bash
git clone --recursive https://github.com/eriken/bhd-mac-port.git
cd bhd-mac-port
launcher/build-app.sh
open "launcher/build/BHD Mac Port Launcher.app"
```

The toolkit build commands, the scripted test runs and the debugging switches are in
[CLAUDE.md](../CLAUDE.md) and [PORTING-NOTES.md](PORTING-NOTES.md).
