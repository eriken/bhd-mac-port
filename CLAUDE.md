# Delta Force: Black Hawk Down, native macOS recomp

Static recompilation of Erik's own copy of Delta Force: Black Hawk Down (2003,
32-bit Windows, D3D8) into a native Mac app, using
[wraitii/recomp-toolkit](https://github.com/wraitii/recomp-toolkit).
Full history, findings and debugging tips: [docs/PORTING-NOTES.md](docs/PORTING-NOTES.md).

## Status (2026-11-27)

- **Game version: v1.5.0.5** (US CD with the patch built in; `VERSION.TXT` says V1.5.0.11).
  Branch `v1505` moved the port from V1.2.2.4; see PORTING-NOTES.md "Moving to v1.5.0.5".
- The game translates (8,289 functions, 1 trapped: a jump table taken for code, never run), plays the intro, reaches the menu with
  music, and **plays the first mission** (Marka Breakdown) start to finish (a scripted run
  idles at the gun until "Game Over"), no special flags needed. Terrain, vehicles,
  soldiers, sky and HUD render.
- **Next step:** Erik playtests for input feel and visual problems. Known gaps: skinned
  (animated) characters and cube-map reflections are skipped; see PORTING-NOTES.md.
- Claude drives the game itself with `scripts/run-scripted.sh` (scripted clicks/keys and
  frame dumps); Erik playtests for feel.
- Multiplayer is out of scope (the toolkit has no networking).

## Layout

| Path | What |
|------|------|
| `game/game.toml` | Game config for the toolkit (`--game-dir game`) |
| `game/metadata/` | Code map the translator reads (copy of `game/analysis/code-map/`) |
| `game/native/` | Hand-written native replacements (`mixer.cpp` = sound mixer) |
| `game/ghidra_scripts/` | Our Ghidra scripts; `ExportCodeMap.java` writes the code map |
| `game/analysis/` | Ghidra project, logs, scratch dumps (ignored, local only) |
| `game/build/` | Build output; `original` links to `install/` (ignored) |
| `install/` | Game files extracted from the v1.5.0.5 CD, plus the movies from the old CD (ignored, never commit). The launcher installs only the 10 files in `game/assets.sha256`, no movies |
| `game/assets.sha256` | SHA-256 of every game file the port reads; the launcher checks these |
| `launcher/` | Swift launcher app. `build-app.sh` makes a checkout-bound `launcher/build/BHD Mac Port Launcher.app`; `package.py` makes the downloadable `BHD Mac Port.app` and DMG (toolkit source and game config; players install the build tools with Homebrew). It builds the game into itself (`Contents/Game/`); disc files and `Saves/` live in `~/Library/Application Support/BHD Mac Port/` |
| `scripts/launcher.py` | What the launcher runs: `status`, `install ARCHIVE`, `build`, `cleanup`, `remove` |
| `third_party/recomp-toolkit` | Toolkit submodule on Erik's fork `eriken/recomp-toolkit`, branch `bhd-port` (on top of `d3d8-win32-gaps`, frozen as upstream PR wraitii/recomp-toolkit#12) |
| `scripts/rebuild-and-run.sh` | Rebuild app and run it for N seconds with a log |
| `scripts/run-scripted.sh` | Same, plus an input script and frame dumps |
| `scripts/addrmap.py` | Maps addresses between two builds of the exe by matching functions |
| `scripts/input/` | Input scripts (`start-mission.txt` = menu to first mission) |

## Commands

Tools need these on PATH: `export PATH=/opt/homebrew/opt/rustup/bin:/opt/homebrew/opt/bison/bin:$PATH`

```bash
W=$(git rev-parse --show-toplevel)   # the checkout
cd $W/third_party/recomp-toolkit
# full re-translate + build (after translator or code-map changes)
.venv/bin/python tools/build.py --game-dir $W/game --regenerate --target app
# rebuild only (native/runtime changes)
.venv/bin/python tools/build.py --game-dir $W/game --target app
# relink game files if game/build was wiped
.venv/bin/python tools/setup.py --game-dir $W/game --install $W/install
```

- Run and log: `scripts/rebuild-and-run.sh 60 runname` (log in `game/analysis/runname.log`).
- Launch for Erik: `open game/build/DFBHDRecomp.app`
- Launcher: `launcher/build-app.sh`, then `open "launcher/build/BHD Mac Port Launcher.app"`.
  Downloadable DMG: `python3 launcher/package.py --sign "Developer ID Application: …" [--notarize PROFILE]` (identity: `security find-identity -v -p codesigning`).
  CI: `.github/workflows/launcher-dmg.yml` (manual or `v*` tag; secrets in PORTING-NOTES.md).
  Check its look without screen recording: `DFBHDLauncher --snapshot out.png fresh|ready|playing|move|busy|tools|setup`.
- See frames without screen recording: `RECOMP_DUMP_FRAME_DIR=<dir>` dumps every presented frame as PNG.
- Mixer debug: `DFBHD_MIX_DEBUG=1` (stats), `DFBHD_MIX_RAW=<file>` (raw PCM).

## Rules

- Erik's disc image folder (path in local memory) is read-only source. Never modify it. The movies in `install/` have no other copy.
- Never commit game files, generated code, binaries or logs.
- Ask Erik before system-wide installs (brew, etc.), pushes or PRs. Repo: github.com/eriken/bhd-mac-port (`main`; the old private repo eriken/delta-force-black-hawk-down-recomp holds the history before 2026-12-01).
- Never edit generated code under `game/build/recomp/gen/`; fix the translator and `--regenerate`.
- Follow the toolkit's own rules in `third_party/recomp-toolkit/AGENTS.md` when editing it
  (no game names in `runtime/`, `dx/`, `host/`; run `tools/test.py --translator` after translator edits).
- Toolkit changes: commit on the fork branch inside the submodule, push, then commit the
  submodule pointer here (see PORTING-NOTES.md "Toolkit edits").
- Erik is a hobbyist: keep updates short and plain.
