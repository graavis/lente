# Lente

Tape saturation, wow and flutter, with a tape stop. *Lente* is Latvian for "tape".

![The Lente window](docs/window.png)

- **Drive and Bias:** tape-style saturation, where highs compress before lows. Bias adds even harmonics.
- **Wow, Flutter and Drift:** slow warble, fast shake and random wandering. The line of tape between the reels shows the actual pitch, live.
- **Spread:** makes left and right wobble separately. At 50% Mix it becomes a wide chorus.
- **Wear, Dropouts and Hiss:** an old tape, as old as you like.
- **Four tape speeds:** 3¾ is dark and unstable, 30 is clean.
- **Tape stop:** slows the tape to a halt, and back up again. Choose its length, from 1/4 to 2 bars, and it follows the song's tempo. You can automate it.
- **Breath:** puts new, soft air back on top of a worn tape.
- **Tone:** tips the whole tape sound darker or brighter.
- **Sync:** locks Wow Rate to the song, from 4 bars to 1/8, so the wobble lands in the same place every time.
- 18 presets

Double-click a knob to reset it, or hold Shift while dragging for fine control.

## Install

| | Mac | Windows | Linux |
|---|---|---|---|
| Download | [Lente-Mac.pkg](../../releases/latest/download/Lente-Mac.pkg) | [Lente-Windows.zip](../../releases/latest/download/Lente-Windows.zip) | [Lente-Linux.tar.gz](../../releases/latest/download/Lente-Linux.tar.gz) |
| Format | Audio Unit and VST®3 | VST®3 | VST®3 |
| Works in | Music apps that load Audio Units or VST3, such as Logic Pro, GarageBand, Cubase, Ableton Live, REAPER, Studio One and Bitwig Studio | 64-bit music apps that load VST3, such as Cubase, Ableton Live, REAPER, Studio One, Bitwig Studio and FL Studio | 64-bit music apps that load VST3, such as REAPER, Bitwig Studio and Ardour |
| Needs | macOS 11 or later, Apple silicon or Intel | 64-bit Windows 10 or 11 | A 64-bit Intel or AMD computer and glibc 2.35 or later, such as Ubuntu 22.04, Debian 12 or Fedora 36 |

These links always give you the newest version. [All releases](../../releases) says what changed in each one.

<img src="docs/vst-compatible-logo.png" alt="VST Compatible" width="110">

The Mac and Windows installers are not signed, so your computer will warn you the first time.

- **Mac:** close your music app and open the `.pkg`. If macOS blocks it, go to System Settings > Privacy & Security and choose Open Anyway. In Logic, Lente is then under Audio FX > Audio Units > internetadraugi.
- **Windows:** close your music app, unzip, and open the `.exe`. If Windows says it protected your PC, choose More info, then Run anyway. Lente is then under Distortion.
- **Linux:** close your music app and unpack the download. In a terminal in that folder, run `./install.sh`. It puts Lente in `~/.vst3` and needs no administrator rights. `./install.sh remove` takes it out again.

Updating? Install over the old version. The new one takes its place, and your projects open with the same settings and the same sound. The installer also removes older copies of Lente from the other plug-in folders, and nothing else. Since 2.3.1 music apps list Lente under internetadraugi; before, that was Dāvis or Davis.

From version 2.2 on, Lente tells you when a newer version is out: a line under the name, with a link to this page. For that it reads the version number from GitHub, at most once a day and only when you open its window. It sends nothing about you or your music. Click the name to turn this off.

On a Mac, the installer adds both an Audio Unit and a VST3. If your music app shows both, pick either: they sound the same. A project keeps using the one it was made with.

Lente adds about 18 ms of delay, because the pitch wobble needs room to move. Music apps make up for it on playback, but you will feel it if you monitor through it while recording.

## What has been tested

Every change is built and tried on Windows Server 2022 and 2025 and on Macs with Apple silicon and Intel, and on Ubuntu 22.04 and 24.04, [by GitHub](../../actions). Each run also updates 2.3.0, with more old copies of Lente in other folders, and checks that one is left, with its settings. On Windows and Mac, each run updates 2.0.0 to the new version, checks that the sound has not changed, and opens a REAPER project made with 2.0.0 (except on the Intel Mac). On Linux, which 2.0.0 did not have, it makes a REAPER project and opens it again. The Mac VST3 is new in 2.3, so there too it makes a REAPER project and opens it again. It also runs Steinberg's VST3 validator, Apple's `auval` and pluginval at its strictest level.

The other music apps in the table load the same formats but are not part of these tests. If Lente misbehaves in yours, please [open an issue](../../issues).

## About version 2

The source code of Lente 1 was lost. Version 2 is new code, written from scratch and tuned against measurements of version 1. It sounds very close, but not identical. It replaces version 1, and songs made with version 1 open with their settings.

Version 2.1 has a new window. Version 2.2 adds Breath, Tone, Sync, the tape stop length, eight presets and the update notice, and groups the knobs. Version 2.3 adds a VST3 for Mac. The new controls start at rest, so older projects sound the same.

## Build

**Mac**, with the Xcode command line tools:

```sh
./build.sh          # Audio Unit, VST3 and installer, into build/mac/
./build.sh test     # also runs the test hosts
./build.sh install  # also installs it for you and runs auval
```

**Windows**, cross-compiled on Linux: see the top of [`win/build.sh`](win/build.sh) for what it needs.

**Linux:** see the top of [`linux/build.sh`](linux/build.sh).

## Release

1. Raise the number in `src/Version.h` and describe the changes under that number in `CHANGELOG.md`.
2. Push that to the `release` branch, not to `main`: `git push origin HEAD:release`.

GitHub then builds all three installers, runs every test, and puts them in a draft [release](../../releases), which only you can see. If a test fails, there is no draft.

3. Open the draft and press Publish.

GitHub then checks the downloads and moves `main` forward, and that turns on the notice in everyone's Lente, within a day.

## Where things are

| Folder | What is in it |
|---|---|
| `src/` | Sound engine, controls, presets, Audio Unit wrapper |
| `ui/` | The window, drawn in plain C++ |
| `vst3/` | VST3 wrapper, and its test host |
| `mac/` | Mac window, for both formats |
| `win/` | Windows window and installer |
| `linux/` | Linux window and installer |
| `pkg/` | Mac installer files |
| `tools/` | Offline renderer, window painter, test host, font cutter |

## Licence

Lente's code is under the [MIT License](LICENSE): use it, change it and share it, as long as you keep the licence text.

These parts are not covered by it and keep their own terms:

- **Typeface** (`ui/FontData.h`): Montserrat, cut down to the letters in use, under the [SIL Open Font License](pkg/FONT-LICENSE.txt).
- **`third_party/stb_truetype.h`** by Sean Barrett: public domain or MIT.
- **Parts inside the VST3 versions:** Steinberg's VST 3 SDK, and on Windows and Linux the compiler's runtime. See [THIRD-PARTY-LICENSES.txt](THIRD-PARTY-LICENSES.txt).
- **The VST Compatible logo**, which belongs to Steinberg.

VST is a registered trademark of Steinberg Media Technologies GmbH. Lente is not affiliated with or endorsed by Apple, Steinberg or Microsoft.
