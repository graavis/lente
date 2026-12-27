# Lente

Tape saturation, wow and flutter, with a tape stop. *Lente* is Latvian for "tape".

![The Lente window](docs/window.png)

- **Drive and Bias:** tape-style saturation, where highs compress before lows. Bias adds even harmonics.
- **Wow, Flutter and Drift:** slow warble, fast shake and random wandering. The green line shows the actual pitch, live.
- **Spread:** makes left and right wobble separately. At 50% Mix it becomes a wide chorus.
- **Wear, Dropouts and Hiss:** an old tape, as old as you like.
- **Four tape speeds:** 3¾ is dark and unstable, 30 is clean.
- **Stop:** a tape stop that you can automate.
- 10 presets

Double-click a knob to reset it, or hold Shift while dragging for fine control.

## Install

| | Mac | Windows |
|---|---|---|
| Download | [Lente-2.0.0.pkg](../../raw/main/downloads/Lente-2.0.0.pkg) | [Lente-2.0.0-Windows.zip](../../raw/main/downloads/Lente-2.0.0-Windows.zip) |
| Format | Audio Unit, for Logic Pro | VST®3, for Cubase and other VST3 hosts |
| Needs | macOS 11 or later, Apple silicon or Intel | 64-bit Windows 10 or 11 |

<img src="docs/vst-compatible-logo.png" alt="VST Compatible" width="110">

The installers are not signed, so your computer will warn you the first time.

- **Mac:** quit Logic and open the `.pkg`. If macOS blocks it, go to System Settings > Privacy & Security and choose Open Anyway. Lente is then under Audio FX > Audio Units > Dāvis.
- **Windows:** close your music app, unzip, and open the `.exe`. If Windows says it protected your PC, choose More info, then Run anyway. Lente is then under Distortion.

Lente adds about 18 ms of delay, because the pitch wobble needs room to move. Music apps make up for it on playback, but you will feel it if you monitor through it while recording.

## About version 2

The source code of Lente 1 was lost. Version 2 is new code, written from scratch and tuned against measurements of version 1. It sounds very close, but not identical. It replaces version 1, and songs made with version 1 open with their settings.

The Windows version has passed Steinberg's VST3 validator under Wine, but has not been tried on a real Windows PC.

## Build

**Mac**, with the Xcode command line tools:

```sh
./build.sh          # component and installer, into build/mac/
./build.sh test     # also runs the test host
./build.sh install  # also installs it for you and runs auval
```

**Windows**, cross-compiled on Linux: see the top of [`win/build.sh`](win/build.sh) for what it needs.

## Where things are

| Folder | What is in it |
|---|---|
| `downloads/` | The installers |
| `src/` | Sound engine, controls, presets, Audio Unit wrapper |
| `ui/` | The window, drawn in plain C++ |
| `win/` | VST3 wrapper, Windows window and installer |
| `pkg/` | Mac installer files |
| `tools/` | Offline renderer, window painter, test host, font cutter |

## Licence

Lente's code is under the [MIT License](LICENSE): use it, change it and share it, as long as you keep the licence text.

These parts are not covered by it and keep their own terms:

- **Typeface** (`ui/FontData.h`): Rounded M+ 1c, cut down to the letters in use, under the [SIL Open Font License](pkg/FONT-LICENSE.txt).
- **`third_party/stb_truetype.h`** by Sean Barrett: public domain or MIT.
- **Parts inside the Windows installer:** Steinberg's VST 3 SDK and the mingw-w64 runtime. See [THIRD-PARTY-LICENSES.txt](THIRD-PARTY-LICENSES.txt).
- **The VST Compatible logo**, which belongs to Steinberg.

VST is a registered trademark of Steinberg Media Technologies GmbH. Lente is not affiliated with or endorsed by Apple, Steinberg or Microsoft.
