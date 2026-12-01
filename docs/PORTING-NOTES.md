# Porting notes

Everything a new session needs to continue the port without re-deriving it.
Short overview and commands are in [../CLAUDE.md](../CLAUDE.md).

## The game

- US CD with patch **1.5.0.5** built in (`VERSION.TXT`: V1.5.0.11). `dfbhd.exe` linked
  2004-01-14, MSVC6, no copy protection.
- sha256 `28c86d6bb34ec2968250f494765ea578b1d4773f049a7a42e9ee83c5cddc9a8e`,
  image base `0x400000`, entry `0x5c4f8b`.
- Imports: D3D8, DSOUND (ordinal 11), DINPUT8, binkw32, DPLAYX/WSOCK32 (multiplayer),
  plus NovaLogic's `IBrowse.dll` and `APIClient.dll` (online play).
- Until 2026-11-27 the port used the English CD V1.2.2.4 (sha256 `945f48c9…cbb22`,
  linked 2003-05-02); that build is in the old private history, which is gone since 2026-12-01.

## Moving to v1.5.0.5 (2026-11-27)

- Source: Erik's v1.5.0.5 US CD as a MODE1/2352 `.bin`/`.cue` image (read-only, outside
  the repo). Convert to an ISO (2048 bytes from offset 16 of each
  2352-byte sector), list it with `7zz`, and extract `DFBHD/data1.hdr` + `data2.cab` with
  the toolkit's unshield (`third_party/recomp-toolkit/third_party/unshield`, built with
  cmake): the game is in `Program_Executable_Files/`.
- The image's three `.BIK` movies have fake sizes that overlap other files, so they are
  copied from the old install (their first MB matches). `_VIDTEST.TXT`, `assets.cd` and
  `dfbhd/` (CC.BIN, BIK links) also come from the old install.
- Ghidra re-analysis and code map as in step 4 above (6,775 functions).
- Every hard-coded address moved. `scripts/addrmap.py OLD.exe OLD_map NEW.exe NEW_map ADDR...`
  matches functions by their instruction sequence with addresses masked (4,814 of 6,761
  match exactly), then lines matched functions up instruction by instruction to map data
  addresses. All hooked functions matched unchanged; the sound timer and the resolution
  label lookup differ only in data addresses. The whole port was the address swap.
- The v1.5 Single Player screen adds a campaign picker and selects no mission, so
  `start-mission.txt` clicks Marka Breakdown before OK.
- The translator traps one body, `00476cd0`: bytes inside a jump table of `00475f60`
  taken for code. Nothing calls it.

## Launcher (2026-11-27)

- `launcher/` is a SwiftUI app (builds with the Command Line Tools alone, so no `@State`:
  that macro's plugin ships only with Xcode). It runs `scripts/launcher.py` and reads its
  `@step` / `@ok` / `@fail` lines. Steps: choose the disc image, install, build, play.
- Two layouts. From a checkout (`launcher/build-app.sh`) it uses the checkout: `install/`,
  `game/build/`, the toolkit venv. The downloadable app (`launcher/package.py`, ~19 MB)
  carries only the toolkit source (`kit/`, tracked files minus other games and the MIDI
  sound fonts), our `game/` (game.toml, assets.sha256, code map, native/) and
  `scripts/launcher.py`. Players install the build tools themselves: the Command Line
  Tools and `brew install python cmake ninja rustup bison && rustup default stable`
  (`SetupStep.all` in `launcher/Sources/DFBHDLauncher/Setup.swift`: the "Set up your Mac"
  sheet, one copyable command per step with a tick when installed; it opens by itself
  once per launch when a tool is missing, and from Requirements in the footer). The app stays read-only: a
  venv from Homebrew's Python, the install and the build go to
  `~/Library/Application Support/BHD Mac Port/` (`DFBHD_DATA_DIR` for testing) through
  `RECOMP_BUILD_ROOT`. The build runs from a copy of the app's `kit/` and `game/` in
  `<data>/source/`, refreshed when `Resources/source.stamp` (written by package.py)
  changes, so moving or replacing the app never strands the CMake and Cargo caches; a
  CMake folder made from another source path is started afresh. The first build compiles the Rust graphics and SDL too (about 4
  minutes on Erik's Mac with warm Cargo caches).
  No game files or translated code are in the app.
- Where things end up (downloadable app, 2026-11-28): the launcher is `BHD Mac Port.app`
  in Applications (it shows a banner and refuses to build when run from the DMG or
  translocated from Downloads). After a build the launcher's Swift code moves the game to
  `Contents/Game/DFBHDRecomp.app` inside itself, then `launcher.py cleanup` deletes
  `build/`, `python/` and `source/`; only `install/` (disc files, read-only) and `Saves/`
  stay in the data folder. Spotlight lists only the launcher. macOS's App Management lets
  an app change its own bundle but blocks other programs (our shell got "Operation not
  permitted"), so the move is in Swift, not the Python helper. Adding the game breaks the
  launcher's code-signature seal; tested 2026-11-28 with the notarized CI DMG: macOS
  still opens it after the first approval, and the game runs from inside it. Updating the
  launcher replaces the app and with it the game, so it rebuilds from scratch (~4 min).
  The disc files stay in Application Support on purpose (Erik's call, 2026-11-28): an
  update then only needs a rebuild, not the disc image again. Dragging the app to the Bin
  leaves them behind; "Remove game…" deletes them.
- Saves and settings: `game.toml` `profile_name = "BHD Mac Port/Saves"` (a toolkit
  setting added on our fork; default is app_name, which put them in
  `Application Support/DFBHDRecomp/`; launcher.py moves that folder over once). The game
  finds `dfbhd.exe` through the path baked in at build time (`install/dfbhd.exe`, the build's
  `original` link resolved); launcher.py also writes `Saves/game-path.txt` as the fallback.
  Its "[host] could not enter" line is the chdir into a checkout that a non-developer run
  doesn't have; harmless. "Remove game…" in the footer
  deletes the game in the app, `install/` and any build files; `Saves/` stays.
  Developer builds from the checkout ignore profile_name (they use `game/build/recomp/profile`).
- An earlier version bundled the toolkit's packager output (standalone Python, CMake,
  prebuilt Rust libraries): 95 MB DMG, Command Line Tools only. Dropped for the Homebrew
  route. If it comes back: Apple's `strip -S` breaks Rust static archives (weak symbols
  become duplicates); build them with `CARGO_PROFILE_RELEASE_DEBUG=false` instead.
- No FFmpeg: `game.toml` `[media] video = false` (a toolkit setting added on our fork,
  `-DRECOMP_VIDEO=OFF`). FFmpeg only decodes movies and ADPCM for the kit; the port plays
  no movies and `mixer.cpp` does the sound. Tested to a mission with no FFmpeg warnings.
  An old build folder keeps stale `libav*.dylib` in the app's Frameworks; harmless.
- The app runs `launcher.py` with macOS's `/usr/bin/python3` (3.9), so launcher.py keeps
  to 3.9 and binds libunshield itself with ctypes instead of importing the toolkit.
  The Swift app checks `xcode-select -p` first: without the tools that Python is a stub
  that pops up Apple's installer.
- Progress: launcher.py prints `@detail` lines (pip downloads, Cargo crates, "Compiling N
  of M" from Ninja) shown under the running step; the card says "Getting ready…" between
  steps, and Build and Play show they wait while the game files are installed.
- Logs: install and build write every line to `last-install.log` / `last-build.log` in the
  data folder (`game/analysis/` in a checkout). Details shows only commands, warnings,
  errors and results (`shown_in_details`), plus the last 40 lines when a tool fails.
- `DFBHD_PACKAGE_OUT` packages somewhere else. Never repackage into `launcher/build/`
  while Erik's launcher runs a build there: it deletes the files the build reads.
- `launcher/package.py [--sign "Developer ID Application: …"] [--notarize PROFILE]` makes
  the app and `launcher/build/BHD Mac Port.dmg`. Notarizing needs a notarytool keychain
  profile (`xcrun notarytool store-credentials`), made by Erik; skipped for the POC.
- `.github/workflows/launcher-dmg.yml` runs package.py on a `macos-15` runner, by hand
  (Actions tab) or on a pushed `v*` tag; a tag run also makes a GitHub release (private while
  the repo is) whose note is `.github/release-notes/<tag>.md` (commit it before tagging;
  tags look like `v0.1.0`). The DMG is a run artifact for 14 days. It signs with Developer ID only when
  the secrets `MACOS_CERTIFICATE` (the .p12, base64) and `MACOS_CERTIFICATE_PASSWORD` exist,
  else ad hoc; it notarizes only when an App Store Connect API key exists too
  (`NOTARY_KEY` = the .p8 contents, `NOTARY_KEY_ID`, `NOTARY_ISSUER_ID`; Developer role). The tag (minus `v`) becomes the app version
  (`DFBHD_VERSION` in build-app.sh). Private repos bill macOS minutes at 10x; a run is a few minutes.
- `launcher.py install` accepts a `.7z`/`.zip` (unpacked with macOS `bsdtar`), `.bin`/`.cue`
  or `.iso`. bsdtar can't read the disc itself (the movie entries point past the end of
  the image), so `launcher.py` reads ISO 9660 directly, raw 2352-byte sectors or 2048,
  and pulls `DFBHD/data1.hdr`, `data1.cab`, `data2.cab` and `CC.BIN`. It opens the
  cabinets with libunshield (built once from the toolkit's copy into
  `<build>/launcher-tools/`), saves only the files named in
  `game/assets.sha256` (a name in several file groups is picked by hash), checks every hash, writes `assets.cd` (`D:`),
  `dfbhd/CC.BIN` and `_VIDTEST.TXT`. Replace keeps no backup: every file of the old
  install the new one lacks (saves, profiles, settings, dev movies) is copied over, then
  the old one is deleted. `DFBHD_INSTALL_DIR` installs elsewhere (testing).
- No movies: `native/disc.cpp` answers the disc check from the launcher's checksum check (`004699d0`, which wanted a 300 MB
  `dfbhdi.BIK`) and skips `dfbhdi.BIK` and `dfbhdo.BIK` in the movie player (`004e6890`),
  which also covers the ending that a campaign's last mission plays through `PLAY_BINK`.
  A missing `dfbhdm.BIK` (mid-campaign) is skipped by the player.
- A replaced cdecl function returns with `c->eip = rd32(ESP); ESP += 4; recomp_return(c)`;
  just returning trips "unexpected guest return".
- Tested: install from the `.7z` in about 20 s, build in about 80 s, then boot to a mission
  from that install.

## How the workspace was built (in order)

1. **Extracted game files.** The original V1.2.2.4 CD image (read-only, outside the repo)
   holds InstallShield CABs. Unpacked `DATA1.CAB` with the toolkit's own `unshield`
   into `install-raw/`, then assembled `install/` (CAB contents + `RESOURCE.PFF` + the `.BIK`
   movies from the CD).
   `install/_VIDTEST.TXT` (empty file) skips the first-run VIDEO_TEST dialog
   (`DialogBoxParamA` is unsupported).
2. **Toolkit.** Erik chose wraitii/recomp-toolkit (over veritr1x/recomp-kit). Submodule at
   `third_party/recomp-toolkit`, now on Erik's fork (see below). Python venv at
   `third_party/recomp-toolkit/.venv` (recreated after the 2026-11-25 folder rename;
   packages from `requirements-dev.txt`).
3. **Installed with Erik's OK:** Homebrew `rustup` (stable), `bison` 3.8 (keg-only),
   `openjdk@21` (keg-only), Ghidra 12.1.3 at `~/Applications/ghidra_12.1.3_PUBLIC`
   (checksum verified). Ghidra's Apple-silicon decompiler natives were built locally
   with `support/gradle/gradlew buildNatives`.
   Ghidra needs `JAVA_HOME=/opt/homebrew/opt/openjdk@21/libexec/openjdk.jdk/Contents/Home`.
4. **Code map.** The toolkit's own Ghidra exporter isn't published, so
   `game/ghidra_scripts/ExportCodeMap.java` writes `recomp-code-map-v3`
   (format from `translator/crates/rk-image/src/code_map.rs`). Run:

   ```bash
   W=$(git rev-parse --show-toplevel)   # the checkout
   ~/Applications/ghidra_12.1.3_PUBLIC/support/analyzeHeadless $W/game/analysis/ghidra dfbhd \
     -import $W/install/dfbhd.exe -overwrite -analysisTimeoutPerFile 7200 \
     -scriptPath $W/game/ghidra_scripts -postScript ExportCodeMap.java \
     $W/game/analysis/code-map 0x00400000 945f48c9087fe73c482bae68f7e661aa39d15912bdd382871b39ff68842cbb22
   cp $W/game/analysis/code-map/* $W/game/metadata/
   ```

   To inspect code in the existing project without re-analysis, use
   `-process dfbhd.exe -noanalysis -readOnly -postScript Around.java 0060c380:14`
   (`Around`, `Decomp`, `RefsTo`, `StringRefs`, `DumpImportCalls` are small helpers).
   **The exporter must not turn READ/WRITE references into data entries**, because the
   self-modifying mixer writes into code bytes.
5. **Translate + build.** 8,211 functions, 0 trapped. 89 functions use the slow fallback,
   mostly AMD 3DNow! (`PF*`) paths; making the game think it's on an Intel CPU should
   avoid them.

## Toolkit edits (on Erik's fork)

Since 2026-11-26 the submodule points at the fork
[eriken/recomp-toolkit](https://github.com/eriken/recomp-toolkit), branch `bhd-port`.
`d3d8-win32-gaps` (upstream `05392ef` plus our first batch) is frozen as
[wraitii/recomp-toolkit#12](https://github.com/wraitii/recomp-toolkit/pull/12); newer work goes
on `bhd-port`, built on top of it, so the open PR does not grow. Later batches go upstream as
small, separate PRs once #12 gets a response; if never merged, we just stay on the fork.

Inside the submodule, `origin` is the fork and `upstream` is wraitii. For a toolkit change:
commit on `bhd-port` in the submodule, `git push`, then commit the new submodule
pointer in this repo. Before upstream commits: run `tools/test.py --translator` (translator
edits), `cargo test --lib` in `graphics/d3d8-wgpu`, `tools/check_game_literals.py`, and
`tools/format.py --write --paths <files>` on touched C++ (not a blanket `cargo fmt`: upstream
has unformatted Rust it would rewrite). To pick up upstream later:
`git fetch upstream && git rebase upstream/main`.

- **`dx/dplayx.cpp` (new):** DirectPlay and lobby calls decline with `DPERR_UNAVAILABLE`.
  Also registers `dpnhpast.dll!DirectPlayNATHelpCreate`: the game's "requires DirectX 8.1"
  check is just loading `dpnhpast.dll`, so it must be loadable. Wired in via
  `dplayx_register()` in `dx/dx.h`, `dx/dx.cpp`, `dx/CMakeLists.txt`.
- **`runtime/kernel32.cpp`:** old `_l*` file API (`_lopen`, `_lread`, ...) and `OpenFile`.
- **`runtime/misc_dlls.cpp`:** SHLWAPI bits, `PtInRect`, `SetMapMode`, `joy*`, and cdecl
  "fail" stubs for `IBrowse.dll` / `APIClient.dll`.
- **Disc drive (`[media] disc_label`):** `tools/game_config.py`, `tools/gen_game_config.py`
  (`RECOMP_DISC_LABEL`) and `runtime/kernel32.cpp`. When set, drive `D:` is a CD-ROM with that
  label and file system `CDFS` (`GetVolumeInformation`, `GetDriveType`, `GetLogicalDrives`,
  `GetLogicalDriveStrings`). Paths on `D:` resolve against the game folder like any drive.
- **`dx/bink.cpp`:** `BinkCopyToBufferRect`.
- **`dx/d3d8.cpp`, `dx/d3d8_bindings.json`, `graphics/d3d8-wgpu/.../device.rs`:**
  `IDirect3DDevice8::GetDisplayMode`; mismatched `BeginScene`/`EndScene` returns `INVALIDCALL`.
- **Translator fixes:**
  1. *Push/jump/return loop.* The mixer does `PUSH imm; JMP helper; RET`, "returning" to the
     pushed address. The toolkit treated each pass as a nested call and overflowed the stack.
     Now lowered to an internal jump (`FunctionIr.pushed_continuations` in
     `rk-core/src/ir.rs`, `return_value` in `rk-emit/src/lib.rs`, `rk-frontend/src/cfg.rs`).
  2. *`JMP $+0` (`EB 00`).* Used as a prefetch flush after self-modifying stores
     (e.g. at `00602650`). It used to emit `recomp_jump`, which dropped the game into the
     slow Cranelift baseline. Now emits nothing.

## CD check (Single Player / Multiplayer greyed out)

- `FUN_004699d0` sets `[0x957dcc]` = 1 only if `<cd>\dfbhd\dfbhdi.BIK` is at least 300 MB and
  `<cd>\` is a `CDFS` volume labelled `DFBHD`. If it is 0, the menu greys out Single Player and
  Multiplayer (`0x4d98fc`, `0x4d998c`). `<cd>` is the 2 bytes in `assets.cd` (written by the
  Windows installer). The game also reads `<cd>\dfbhd\CC.BIN` and plays movies from there.
- Fix: `game.toml` `[media] disc_label = "DFBHD"`, plus these files in `install/`:
  `assets.cd` = `D:` (no newline), `dfbhd/CC.BIN` copied from the disc (`usqq`), and
  `dfbhd/DFBHD{I,M,O}.BIK` hard-linked to the movies in `install/`.

## Sound mixer (native port)

- The MMX mixer `FUN_0060c3b2` patches its own loop per channel (24 sites from `0060c8d6`:
  opcode A1/E9, step/offset immediates, 8/16-bit MOVSX form, SAR/SHL).
- `game/native/mixer.cpp` replaces `FN_0060c380` (via `[translate] native` in `game.toml`,
  mapped in `game/native/dfbhd_native.h`). It reads the patched operands from the guest code
  bytes and calls the translated `00605feb` when a channel ends.
- Output: 22050 Hz, 16-bit stereo. Verified with menu music on 2026-11-25
  (`game/analysis/menu-music-capture.wav`).

## Music streaming (2026-11-26)

- The feeder `0056e310` runs from a 25 ms `timeSetEvent` callback (`00568f60`). It tops the
  128 KB looping buffer up to about 150 ms ahead of the play cursor, measured from its own
  write offset `[f644e0]`. If the cursor ever passes the write offset it reads a full ring
  and writes nothing for a lap, while the old lap repeats: that was the skip/loop.
- Fixed in the toolkit (`bhd-port`): the ring's first write keeps the clock position;
  window focus is resynced (macOS can drop the focus-gained after a mode change, and
  `WM_KILLFOCUS` turns the game's timer work off); mm timers also fire when a thread leaves
  its last critical section, so loading (no message polls for up to 10 s) keeps feeding.
- `game/native/sound_timer.cpp` replaces `00568f60`: it feeds music in the background too
  (game clock still pauses, as before), and rewinds a freshly restarted, still-empty ring to
  0 before the feeder looks. The game rebuilds its sound engine (`00605b31`) on focus gain;
  without the rewind that cost a silent 1.5 s lap.
- Debug aids: `RECOMP_HOST_AUDIO_CAPTURE=<wav>` records the host mix; `DFBHD_MIX_RAW` the
  game's mixer output; `RECOMP_TRACE_POINTER=1` logs focus changes.

## Mouse look (2026-11-26)

- The game reads no DirectInput mouse. Mouse look is `004b2300` → `00564a70`: drain
  WM_MOUSEMOVE (handler `567710` stores x,y in `[f655e0]`/`[f655e4]`), delta = x - 320,
  then SetCursorPos to the client center. It runs every 4 sim sub-steps (about 70 Hz)
  and spreads the delta over the sub-steps.
- The toolkit only captured the pointer for DirectDraw or DirectInput mouse games, so the
  free OS cursor never went back to center: turning was too fast and jumpy. The
  `[input] capture_window_mouse = true` option turns capture on (click inside), re-captures
  on focus return, and SetCursorPos now moves the captured cursor.
- The game draws its own menu cursor, so the hidden OS cursor is fine.

## Video options (2026-11-26)

`game/native/video_options.cpp` reworks the General (Video) options screen:

- Only Resolution, Difficulty and Gamma are shown. The menu text (`dfvmenus.mnu`,
  `OPT_VIDEO`) is edited in guest memory before the parser `00577fe0` reads it:
  hidden blocks become spaces, moved rows get new `Y=` values (same length).
- Fixed values, set before the clamp `004d8830`: terrain 3, object 2, texture 0,
  particles 2, shadows 3, bit depth 32, FSAA off (the toolkit has no MSAA), water 1.
  Water 2 and 3 crash the renderer (fog with DESTBLEND=SRCALPHA; FVF `0x1404C4`).
- Resolution reuses slots 3-6: Original (800 wide), Enhanced (55% of the screen),
  Enhanced 2x (85%), Native (full screen). `0046aa10` gets the width as its slot
  (unknown slots mean width = height = slot) and the height is patched into
  `005a8a70` and the height globals. Labels come from records returned for
  `00577760("OPT_TEXTRES", slot)`.
- The screen size is read once per session: in full screen macOS reports the area
  below the notch (1728x1084 here, not 1728x1117).
- `[settings] window_at_mode_size = true` (toolkit) keeps the window at the mode's size.
- Gamma: the slider `004e6e40` and arrows `004e6ee0` are disabled unless `a342a8`
  (device can set gamma) is set, so the wrappers set it. The toolkit applies the
  `SetGammaRamp` ramp to presented frames (GPU handoff and CPU readback). Left arrow
  brightens; the saved default 0.8 is a little brighter than neutral 1.0.
- Shrinking the window while the mouse was captured left the hidden OS cursor outside
  it, so the next click (e.g. Exit Game) hit the desktop. Fixed in the toolkit host.

## Controls screen (2026-11-27)

`game/native/controls.cpp` turns the Options "Remap" tab into "Controls":

- The Keyboard/Mouse tabs (`bControl1/2`) and Game Defaults (`bKeyDFLT`) are blanked out
  of the menu text (same edit as the Video screen); the help text moves up.
- One list for both devices. Input_remap `004e4a70` starts the wait in mouse mode (which
  hooks the mouse callback `004e3370`) and also sets the keyboard wait flag; the pump
  `004e2a40` gets the mouse if a button was pressed (`a78fbc`), else the keyboard. A new
  binding clears the action's binding on the other device. Rows show "Key", "Mouse 2" or,
  for defaults with both, "Enter, Mouse 1".
- 43 actions are dropped from the list (`004e34e0`) and unbound, matched by internal name
  (player table `+0x35dc`, 0x40 per action, name at `+0x1e`). Unbinding also runs before
  `004e29c0` copies the player's table into the action table `00627bf0` that play reads.
- Strings: `00577840(table, name)`; for the string table `f663c0` the node's `+0x24` is a
  record (text `+0x24`, hotkey letter index `+0x28`, from "{hot}"). Lookups of OPT_Remap,
  OPT_Inv_Y_Mouse, OPT_Control and REMAP_Keyboard return copies with new text. Do not write into the
  game's table: it frees records into its own pool on screen unload (crash at `0056ee20`).
- `DFBHD_CONTROLS_DEBUG=1` prints every list row with its internal name.

## Debugging tips

- Claude has no screen-recording permission. Use `RECOMP_DUMP_FRAME_DIR=<dir>` to dump frames
  as PNG (`RECOMP_HOST_DUMP_EVERY` produced nothing).
- The app prints a summary on exit (COM objects, audio, draws), which is useful for spotting
  where things stall.
- lldb works on `game/build/DFBHDRecomp.app/Contents/MacOS/DFBHDRecomp`.
- SDL's `SDL_DisableScreenSaver` takes a "keep display awake" power assertion. On 2026-11-25 two
  test runs force-killed with `kill -9` left stale assertions behind (seen in
  `pmset -g assertions` after the processes were gone), which blocked the screen saver.
  Prefer `kill -TERM` first in scripts, and check `pmset -g assertions` after test runs.
- The auto-mode permission classifier blocked cmake/ninja builds until Erik approved them.

## Into a mission (2026-11-26)

Scripted input drives the game without anyone at the keyboard:
`scripts/run-scripted.sh SECS NAME scripts/input/start-mission.txt` rebuilds, runs with
`RECOMP_INPUT_SCRIPT`, dumps frames to `game/analysis/frames-NAME/` and logs to
`game/analysis/NAME.log`. The script skips the intros (Escape), clicks Single Player,
Marka Breakdown OK, New Mission, then Continue after loading. Syntax:
`third_party/recomp-toolkit/host/script.h`.

`RECOMP_D3D8_SURVEY=1` makes the renderer skip draws it cannot do (instead of aborting)
and prints a table of them on exit. With it, Marka Breakdown loads and plays: vehicles,
soldiers, weapon, HUD, minimap and (since the zero-normal lighting fix) the terrain render.

Toolkit renderer changes for this (now commits on the fork):

- **Vertex declarations with extra texture sets** (`shader.rs` `truncated_fvf`): position +
  normal + 4 UV sets (stride 64) draws as 0x112 using each vertex's first 32 bytes.
- **Undrawable declarations / pixel shaders are created, their draws skipped** with a
  one-time warning: skinned meshes (blend weights + UBYTE4 indices; the game creates them
  with software vertex processing) and TEXM3X3VSPEC cube-reflection pixel shaders.
- **ps.1.x co-issue** (`+` pairs) implemented: both read the registers from before the pair.
- **`CreateCubeTexture` refused** (`INVALIDCALL`); the game takes its failure path.
- **`D3DTA_SPECULAR`** as a texture-stage argument (alpha reads as 1).
- **FVFs 0x1C2, 0x2C2** (XYZ/DIFFUSE/SPECULAR/TEX1-2; vertex specular reads as 0) and
  **0x212** (XYZ/NORMAL/TEX2, lit like 0x112).
- **Indexed triangle strips**: the toolkit used 2 (= LINELIST) for strips; now 5, with
  alternating winding like the non-indexed path.
- **`GetTransform`**: answered from a copy of what `SetTransform` stored.
- **`texm3x2pad`/`texm3x2tex`** (opcodes 71/72, 2026-11-29): the skin shaders use them. While
  they were refused the game drew faces without a pixel shader, so the face's object-space
  normal map showed as colour (blue/pink faces). Texture coordinate z now reaches the pixel
  stage (`tz` varying) for these rows.
- **Texture stages 2 and 3, and border colour** (2026-11-29): shadows in River Raid (around
  Brava) drew as big hard-edged dark patches on walls. The game draws shadows as an extra
  fixed-function pass (blend DESTCOLOR/ZERO): stage 0 the shadow map and stage 1 a 32x4 ramp,
  both with camera-space texgen, then stage 2 `ADD DIFFUSE, CURRENT` with no texture, which
  fades the shadow out through the vertex colour. The renderer only ran stages 0 and 1, so the
  fade was dropped. Now `StagesUniform` holds 4 stages (`fixed_function.rs`; draw uniform
  offsets moved in `device.rs`), the textured shader evaluates stages 0-3, and a raw
  `COLOROP = DISABLE` ends the chain as in D3D8 (`DeviceState::stage_ends_cascade`; raw
  because an unbound texture read resolves to a pass-through DISABLE). A stage may select
  coordinate sets 2-7; sets the FVF lacks read (0, 0). Stages 2-3 run only for draws without
  a vertex shader. `D3DTSS_BORDERCOLOR` is now honoured for `D3DTADDRESS_BORDER` too.
  `RECOMP_D3D8_ZBIAS_SCALE` was ruled out. Erik confirmed the shadows look right.

## Open items

- [x] Get into a single-player mission (done with scripted input + survey mode).
- [x] **Terrain** (2026-11-26): FVFs 0x142/0x242/0x1C2/0x2C2 drawn with `D3DRS_LIGHTING`
      on but no normals now go through CPU lighting with a zero normal, as D3D does (only
      ambient/emissive contribute). The lit vertex record grew to 44 bytes to carry UV set 1
      (the terrain detail texture). Ground, hills, sky and buildings render.
- [x] Fog under modulate blends (DESTCOLOR/SRCCOLOR), non-indexed line strips, light
      indices above 7, NaN-distance lights, and camera-space texgen with a pixel shader
      (TCI 0x20000, TTF 0x3, on terrain): all done 2026-11-26. **The mission now runs
      without `RECOMP_D3D8_SURVEY=1`** (4-minute scripted run ends at the game's own
      "Game Over. Mission Incomplete." screen because nobody mans the gun).
- [ ] Skinned meshes (vertex blending, declaration with blend weights + UBYTE4 indices)
      and TEXM3X3VSPEC cube-map reflections are still skipped with a warning.
- [x] Pixel shaders using `texm3x2pad`/`texm3x2tex` (faces): implemented 2026-11-29.
- [ ] Only one mission and one scripted path tested; other missions may hit new gaps.
      Use `RECOMP_D3D8_SURVEY=1` to list them in one run.
- [ ] Fake an Intel CPU to avoid the 3DNow! fallbacks (performance).
- [x] Toolkit fixes on a fork and offered upstream (wraitii/recomp-toolkit#12, 2026-11-26).
