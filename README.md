# BHD Mac Port

Play **Delta Force: Black Hawk Down** (NovaLogic, 2003) as a native app on Apple silicon
Macs, from your own copy of the game.

The original is a 32-bit Windows game. This project turns it into a real Mac program, so
there's no emulator, Wine or Rosetta involved. A small launcher app does the work: you
give it your disc image, it builds the game on your Mac, and you click Play.

> This is a fan project, not affiliated with NovaLogic or THQ Nordic. It contains no game
> files: you need your own copy of the game.

## What works

- The single-player campaign: menus, music, sound, terrain, vehicles, soldiers and HUD.
- Mouse look and remappable keyboard and mouse controls.
- Windowed or full screen, with resolutions that fit modern displays.

Not there yet:

- **Multiplayer** isn't supported.
- Some animated character models and shiny reflections aren't drawn yet.
- The intro and ending movies are skipped.
- Mostly tested on the first mission. Others may still have problems; please report them.

## What you need

- A Mac with Apple silicon (M1 or newer), running macOS 14 Sonoma or later.
- About 5 GB of free space while building. Once built, the game takes about 900 MB.
- **The 1.5.0.5 version of the game**, as an image of your own CD: a `.bin`/`.cue` pair, an `.iso`,
  or a `.7z` or `.zip`. The launcher checks every file against known checksums, so other
  versions are refused.
- A few free developer tools, installed once (the launcher walks you through it):
  Apple's Command Line Tools and some build tools from [Homebrew](https://brew.sh).

## Install and play

1. Download the latest `Black-Hawk-Down-….dmg` from the
   [Releases](../../releases) page.
2. Open it and drag **BHD Mac Port** into your Applications folder.
3. Open it from Applications or Spotlight. The first time, macOS asks whether you want to
   open an app downloaded from the internet. Choose **Open**.
4. If some tools are missing, a **Set up your Mac** sheet lists them. Paste each command
   into Terminal, then choose **Check again**.
5. Choose your disc image. The launcher copies out and checks the game files (about
   20 seconds).
6. Click **Build**. The first build takes about 5 minutes.
7. Click **Play**.

After that, opening BHD Mac Port and clicking Play is all it takes.

## Where your files go

| What | Where |
|------|-------|
| The launcher, with the game inside it | `/Applications/BHD Mac Port.app` |
| Files from your disc | `~/Library/Application Support/BHD Mac Port/install/` |
| Saves and settings | `~/Library/Application Support/BHD Mac Port/Saves/` |

**Show game folder** in the launcher opens that folder.

- **Updating:** drag the new version into Applications over the old one, open it and click
  Build again. Your disc files and saves stay where they are.
- **Uninstalling:** click **Remove game…** in the launcher first. It deletes the game and
  the disc files and keeps your saves. Then drag the app to the Bin. To delete your saves
  too, delete the `BHD Mac Port` folder in Application Support.

## Troubleshooting

- **"Move BHD Mac Port to your Applications folder"**: the launcher only builds when it
  runs from Applications, because it puts the game inside itself. Drag it there and open
  it from there.
- **The disc image is refused**: it's probably a different version of the game.
  Only version 1.5.0.5 is supported.
- **Something else**: open an issue with what you did and what happened. A screenshot of
  the launcher helps.

## For the curious and for developers

- [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md) explains how a Windows game becomes a Mac
  app, and what had to be done to make this one work.
- [docs/PORTING-NOTES.md](docs/PORTING-NOTES.md) is the full working log: addresses, fixes,
  debugging tips.
- [CLAUDE.md](CLAUDE.md) has the repository layout and the build commands.

This port is for macOS on Apple silicon only. Pull requests that add Windows or Linux
support will be closed; that's what forks are for.

The port is built on [recomp-toolkit](https://github.com/wraitii/recomp-toolkit) by wraitii,
used here through a fork with the fixes this game needed
([third_party/recomp-toolkit](third_party/recomp-toolkit)).

## License

The code in this repository is under the [MIT License](LICENSE). It covers only this
project's own code: Delta Force: Black Hawk Down and its files belong to their owners and
are not included. Delta Force is a trademark of its owner; this project uses the name only
to say which game it works with.
