# Ducker

[![build](https://github.com/HelgeSverre/ducker/actions/workflows/build.yml/badge.svg)](https://github.com/HelgeSverre/ducker/actions/workflows/build.yml)
![version 0.1.0](https://img.shields.io/badge/version-0.1.0-informational)
![VST3](https://img.shields.io/badge/VST3-supported-success)
![CLAP](https://img.shields.io/badge/CLAP-supported-success)
![LV2](https://img.shields.io/badge/LV2-supported-success)
![Audio Unit](https://img.shields.io/badge/Audio%20Unit-supported-success)
[![licence MIT](https://img.shields.io/badge/licence-MIT-blue)](LICENSE)

**Lowers the level of a signal with a curve that you draw.**

A bass and a kick drum at the same time use the same room in a mix. Ducker
lowers the level of a track for a moment, in time with the tempo, when a note
arrives, or when another signal gets loud. The curve sets how the level comes
back. The two bands can get different amounts, so the low end makes room for
the kick while the rest of the sound stays.

![The Ducker editor](docs/screenshots/ducker-bands.png)

## What it does

- **A curve over one cycle.** Eight factory shapes, or a curve of up to 16
  nodes that you draw. Each line between two nodes can bend.
- **Three triggers.** The curve repeats in time with the host, or it runs one
  time for each MIDI note, or one time when a sidechain signal rises above a
  threshold.
- **Two bands.** A crossover frequency splits the signal. The band above it
  gets a share of the gain change, from all of it to none.
- **A mono low end.** The band below the crossover frequency can be made
  mono, with the split filter of
  [Monolizer](https://github.com/HelgeSverre/monolizer).
- **Two filter modes.** Minimum phase has no latency. Linear phase has no
  phase shift and reports its latency to the host.
- **Live display.** The position in the cycle, and the level of the input and
  the output in each part of the cycle.
- **A monitor for the removed signal.** Listen to what the plugin takes away.

## Formats and systems

| Format | Bundle | Sidechain input |
| --- | --- | --- |
| VST3 | `Ducker.vst3` | Yes |
| CLAP | `Ducker.clap` | Yes |
| LV2 | `Ducker.lv2` | Yes |
| Audio Unit (macOS) | `Ducker.component` | No |

The plugin has two inputs, two outputs, a stereo sidechain input and a MIDI
input. It is developed and tested on macOS. The build also has Linux and
Windows targets.

The Audio Unit has no sidechain input, because the Audio Unit wrapper of the
plugin framework gives a host one input bus. In the Audio Unit, the Audio
trigger listens to the input of the plugin. The Audio Unit has the type
"music effect" (`aumf`), because it takes MIDI notes.

There is no installer yet. Build the plugin from source: see [Build](#build).

## Controls

### The header

| Control | What it does |
| --- | --- |
| **Preset** | The name of the preset in use, or "Custom" after a change of a control. A click opens the list of presets. The left and right buttons load the previous and the next factory preset. |
| **Size** | The editor size: 100 %, 150 % or 200 %. A click opens the list. |
| **Bypass** | Yellow while the plugin processes. A click bypasses it. |

### Presets

A preset sets every control except Bypass and LISTEN, and it sets the curve.
The list has the factory presets, then **Open…** and **Save…**.

| Preset | What it does |
| --- | --- |
| Classic Pump | The default: a duck on each beat. |
| Sub Duck | Only the band below 150 Hz ducks. That band is mono. |
| Clean Sub Duck | As Sub Duck, at 100 Hz and with linear phase. |
| Tight Kick | A short duck. The high band ducks by a third of the low band. |
| Early Duck | The duck starts 12 ms before the beat. |
| Soft Glue | A duck of 30 % with slow edges. |
| Long Tail | A drawn curve: the level comes back over the whole beat. |
| Half Time Swell | One slow rise for each half note. |
| Triplet Pump | A duck on each quarter-note triplet. |
| Offbeat Gate | Closed on the beat, open after it. |
| Gallop Gate | A drawn curve: open for two sixteenth notes, closed for one, open for one. |
| Stairs | A drawn curve: four steps down in one bar. |
| Saw Chop | A drawn curve: the level falls over each eighth note. |
| Tremolo | A sine curve of 60 % on each sixteenth note. |
| Kick Follower | The Audio trigger: a duck for each peak of the sidechain input. |
| Note Duck | The MIDI trigger: a duck for each note. |

**Save…** writes the settings to a file, and **Open…** reads one. Both use
the file window of the system. The name of the file becomes the name of the
preset.

No preset format works in all plugin formats, so a preset file is JSON text
that every format of the plugin reads:

```json
{
  "format": "ducker-preset",
  "version": 1,
  "name": "Long Tail",
  "parameters": {
    "depth": 100,
    "smooth": 25,
    "offset": 0,
    "rate": 4,
    "trigger": 0,
    "shape": 8,
    "split": 120,
    "high": 100,
    "mono_low": 0,
    "phase": 0,
    "mix": 100,
    "threshold": -24
  },
  "curve": [
    [0, 0, 0],
    [0.06, 0, -0.25],
    [1, 1, 0]
  ]
}
```

- `parameters` has the values that the editor shows. `rate`, `trigger`,
  `shape` and `phase` are the number of the entry in their list, from 0.
- `curve` has one entry for each node: position, level, tension. The plugin
  uses it while `shape` is 8 (Custom).
- A parameter that is not in the file gets its default value. The plugin
  ignores keys that it does not know.

The presets of the host (`.vstpreset`, `.aupreset`, the presets of a DAW)
work too: the plugin state holds the same data.

### Trigger

| Control | Values | Default | What it does |
| --- | --- | --- | --- |
| **Sync / MIDI / Audio** | | Sync | What starts the curve. **Sync**: the curve repeats and follows the position of the host. While the host stands, the curve runs on at the tempo. **MIDI**: a note starts the curve. **Audio**: the sidechain signal starts the curve when it rises above THRESH. With MIDI and Audio the curve runs one time and then stays at its end. |
| **RATE** | 1/1, 1/2, 1/4., 1/2T, 1/4, 1/8., 1/4T, 1/8, 1/8T, 1/16, 1/16T, 1/32 | 1/4 | The length of one cycle. A click on the value opens the list. The arrows at the ends select the previous and the next value. |
| **THRESH** | -60 dB to 0 dB | -24 dB | The level that starts the curve with the Audio trigger. Drag it up or down. The next start is possible after the level fell 3 dB below this value, and not sooner than 30 ms after the last start. |

### Curve

| Knob | Range | Default | What it does |
| --- | --- | --- | --- |
| **DEPTH** | 0 % to 100 % | 100 % | How much the curve lowers the level. At 100 % the bottom of the curve is silence. At 50 % it is half the level. |
| **SMOOTH** | 0 % to 100 % | 20 % | Rounds the corners and the steps of the curve. The time constant goes from 0.5 ms to 40 ms. |
| **OFFSET** | -50 ms to +50 ms | 0 ms | Moves the curve in time. A negative value starts it earlier. With MIDI and Audio a negative value does nothing, because the curve cannot start before its trigger. |

### Band

| Control | Range | Default | What it does |
| --- | --- | --- | --- |
| **SPLIT** | 20 Hz to 1000 Hz | 120 Hz | The crossover frequency between the low band and the high band. |
| **HIGH** | 0 % to 100 % | 100 % | The share of the gain change that the high band gets. 100 %: both bands get the same gain. 0 %: only the low band changes. |
| **MONO LOW** | Off, On | Off | Makes the low band mono: it removes the difference between left and right below SPLIT. |
| **PHASE** | Minimum, Linear | Minimum | How the bands are made. A click opens the list. See [How it works](#how-it-works). A host cannot automate this control, because it changes the latency. |

SPLIT and PHASE are dimmed while HIGH is at 100 % and MONO LOW is off. The
split filter is then not in the signal.

### Output

| Control | Range | Default | What it does |
| --- | --- | --- | --- |
| **MIX** | 0 % to 100 % | 100 % | The share of the processed signal in the output. |
| **LISTEN** | Output, Removed | Output | **Removed** plays the signal that the plugin takes away. A click opens the list. |

### Knobs

| Action | Result |
| --- | --- |
| Drag up or right | Raises the value. Hold Shift for a fine change. |
| Double-click the knob | Sets the default value. |
| Double-click the value | Lets you type a value. Enter takes it, Escape cancels. "1.2k" is 1200. |
| Scroll | Changes the value in steps of 1 %. Hold Shift for smaller steps. |
| Arrow keys | Change the knob that was clicked last. Shift gives steps of 10 %. |

## The display

The display shows one cycle. The left edge is the start of the cycle. The
top edge is the full level and the bottom edge is silence at DEPTH 100 %.

| Part | Meaning |
| --- | --- |
| **Yellow curve** | The level of the low band. |
| **Light grey curve** | The level of the high band. It is the yellow curve when HIGH is at 100 %. |
| **Bars** | The peak level of the input (dark) and of the output (lighter) in each of 96 parts of the cycle. With LISTEN at Removed, the lighter bars show the removed signal. |
| **Vertical line** | The position in the cycle now. With MIDI and Audio it shows only while the curve runs. |
| **Squares** | The nodes of the curve. |
| **Rings** | The handle of a line that can bend. |

| Action | Result |
| --- | --- |
| Drag a square | Moves the node. A node stays between its neighbours. The first and the last node move up and down only. |
| Double-click a square | Removes the node. The first and the last node stay. |
| Double-click an empty place | Adds a node. |
| Drag a ring up or down | Bends the line. |
| Double-click a ring | Makes the line straight. |

A change of a factory shape makes a copy of it. The plugin then plays the
copy, and no shape of the SHAPE row is lit. The copy is saved with the
session.

With **Snap** on, a node moves in steps of 1/16 of the cycle and 1/8 of the
level. Hold Shift to move it without the steps.

The **band column** at the right shows the two bands and how much each one is
lowered at the bottom of the curve. Drag in the column to move SPLIT.

The bars and the vertical line need a host that runs the editor in the same
process as the plugin. Most hosts do. In another host the editor works, but
it shows neither.

More pictures:
[the default settings](docs/screenshots/ducker.png),
[a drawn curve with the MIDI trigger and linear phase](docs/screenshots/ducker-custom.png),
[the Audio trigger with LISTEN set to Removed](docs/screenshots/ducker-audio.png),
[the open list of RATE](docs/screenshots/ducker-list.png),
[the list of presets](docs/screenshots/ducker-presets.png).

## How it works

The curve gives a level `c`, 0 to 1, for the position in the cycle. SMOOTH
is a one-pole lowpass filter on that level. The level becomes a gain for each
band:

```
low gain  = 1 - Depth * (1 - c)
high gain = 1 - Depth * High * (1 - c)
```

The plugin converts left and right to mid, `(L + R) / 2`, and side,
`(L - R) / 2`. It splits each into a low part and a high part and builds the
output from the parts:

```
mid  = high gain * mid high + low gain * mid low
side = high gain * side high + low gain * (1 - Mono Low) * side low
```

With HIGH at 100 % and MONO LOW off, both gains are equal. The output is then
the input times the gain, and the split filter is not in the signal. With
DEPTH at 0 % or MIX at 0 % the output is the input, bit for bit.

The split is the one of Monolizer:

- **Minimum phase.** A chain of four filter stages. The two parts are in
  phase with each other at every frequency, and each has a share of 50 % at
  the crossover frequency. The whole signal gets the phase shift of an
  allpass filter. No latency.
- **Linear phase.** A symmetric FIR filter with the same frequency response.
  No phase shift. The latency is 4608 samples at 44.1 kHz and 48 kHz, and
  twice as much for each doubling of the sample rate.

### Source files

| File | Content |
| --- | --- |
| `dsp/curve.h` | The curve: nodes, factory shapes, the table, the text form. |
| `dsp/width_filter.h` | The minimum-phase split. |
| `dsp/linear_phase.h` | The FFT, the FIR design, and the convolver. |
| `plugin/DuckerDSP.hpp` | The processor. |

## Build

You need CMake 3.15 or later, Ninja, a C++17 compiler, Python 3, and
[`just`](https://github.com/casey/just). The first configure downloads a
pinned revision of the
[DISTRHO Plugin Framework](https://github.com/DISTRHO/DPF) (DPF).

```
just build      # the bundles go to output/
just install    # copy them to the plugin folders of the current user
```

The recipes run on macOS, Linux and Windows. On Windows they run in
PowerShell and build with MinGW-w64 (`gcc`, `g++` and `ninja` on the `PATH`,
for example from MSYS2), because DPF does not build with Visual Studio. On
Linux, the editor needs the X11 and OpenGL development packages:
`libx11-dev libxext-dev libxrandr-dev libxcursor-dev libgl1-mesa-dev
libdbus-1-dev` on Debian and Ubuntu.

| Command | Purpose |
| --- | --- |
| `just build` | Configure and build everything. Copies the plugin bundles to `output/`. |
| `just test` | Build and run all tests. |
| `just warnings` | A strict warning pass (`-Wall -Wextra -Wpedantic -Werror`) over the headers. |
| `just ui` | Open the standalone editor. It plays a built-in test signal. |
| `just screenshots` | macOS and Linux: write the pictures in `docs/screenshots/` again. |
| `just display-test` | macOS: move the editor window between displays with different scales and write a PNG after each move. |
| `just install` | Copy the bundles from `output/` to the plugin folders of the current user (table below). |
| `just validate` | macOS and Linux: validate the LV2 bundle. On macOS, also install the plugin and run `auval`. |
| `just validate-hosts` | macOS and Linux: run `pluginval` at strictness 10 on the VST3 and the Audio Unit, and `clap-validator` on the CLAP bundle. |
| `just sign "<identity>"` | macOS: sign the bundles in `output/` with a Developer ID identity and the hardened runtime. |
| `just notarize <profile>` | macOS: send the signed bundles to the Apple notary service and staple the tickets. Create the profile once with `xcrun notarytool store-credentials <profile>`. |
| `just clean` | Delete `build/` and `output/`. |

`just --list` shows only the recipes for the system it runs on.

`just install` needs no administrator rights. It copies to these folders:

| System | VST3 | CLAP | LV2 | Audio Unit |
| --- | --- | --- | --- | --- |
| macOS | `~/Library/Audio/Plug-Ins/VST3` | `~/Library/Audio/Plug-Ins/CLAP` | `~/Library/Audio/Plug-Ins/LV2` | `~/Library/Audio/Plug-Ins/Components` |
| Linux | `~/.vst3` | `~/.clap` | `~/.lv2` | |
| Windows | `%LOCALAPPDATA%\Programs\Common\VST3` | `%LOCALAPPDATA%\Programs\Common\CLAP` | `%APPDATA%\LV2` | |

The environment variables `DUCKER_BUILD_DIR`, `DUCKER_OUTPUT_DIR`, and
`DUCKER_BUILD_TYPE` change the defaults. `DUCKER_CMAKE_FLAGS` adds CMake
arguments to the configure step, for example `-DDUCKER_BUILD_STANDALONE=OFF`
on a machine without an audio backend.

## Layout

| Path | Content |
| --- | --- |
| `dsp/` | The curve, the split filter, and the linear-phase filter. Header-only. |
| `plugin/` | The plugin (`DuckerPlugin.cpp`), the processor (`DuckerDSP.hpp`), parameters and factory presets (`Parameters.hpp`), the preset file format (`Presets.hpp`), the measurements that the editor reads (`DuckerShared.hpp`), the editor (`DuckerUI.cpp`), and its layout (`DuckerUIModel.hpp`). |
| `plugin/ui/` | Editor components: drawing, screenshot capture, drag, scroll. |
| `tests/` | One test program for each area. |
| `tools/` | The DPF patches (`patch_dpf.py`), `screenshots.sh`, `display_test.sh`, and the LV2 vocabulary for validation. |
| `assets/ui/runtime/` | The fonts that the plugin contains. |

Parameter IDs and ranges are a contract with host sessions. Do not rename,
reorder, or remove an entry of `ParameterId` in `plugin/Parameters.hpp`. Add
new parameters at the end. The same holds for the factory presets in `kPrograms`
and the rates in `kRates`: hosts store the numbers.

## Licence

[MIT](LICENSE).

The plugin contains the Schibsted Grotesk and JetBrains Mono fonts, which
have the SIL Open Font License (see `assets/ui/ui-font-OFL.txt` and
`assets/ui/ui-mono-OFL.txt`). It is built with DPF, which has the ISC
licence.
