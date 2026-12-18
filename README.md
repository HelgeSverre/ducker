# Ducker

[![Build](https://github.com/HelgeSverre/ducker/actions/workflows/build.yml/badge.svg)](https://github.com/HelgeSverre/ducker/actions/workflows/build.yml)
![VST3](https://img.shields.io/badge/VST3-supported-success)
![CLAP](https://img.shields.io/badge/CLAP-supported-success)
![LV2](https://img.shields.io/badge/LV2-supported-success)
![Audio Unit](https://img.shields.io/badge/Audio%20Unit-supported-success)
[![Licence MIT](https://img.shields.io/badge/licence-MIT-blue)](LICENSE)

**Duck a bassline on every beat, on a MIDI note or when the kick hits.**

Draw the curve that brings the sound back. You can duck just the low end to
make room for the kick while the upper notes ring out.

[Install](#install) · [Quick start](#quick-start) · [Controls](#controls) · [Build](#build) · [References](#references)

[![Ducker with a 120 Hz split, full ducking below it and 35% above it](docs/screenshots/ducker-bands.png)](docs/screenshots/ducker-bands.png)

[Default settings](docs/screenshots/ducker.png) · [MIDI trigger](docs/screenshots/ducker-custom.png) · [Audio trigger](docs/screenshots/ducker-audio.png)

## What it does

- **Draw the recovery.** Start with one of eight shapes or draw a curve with up to 16 points.
- **Choose what starts it.** Sync to the song, send MIDI notes or feed a kick into the sidechain.
- **Split the signal.** Set how much the high band ducks and optionally make the bass mono.
- **Hear what changed.** Switch **LISTEN** to **Removed** to solo what the curve takes away.

## Formats and systems

Ducker is a stereo audio effect with MIDI input. For a kick on a separate
track, choose a format with an external sidechain.

| Format | Bundle | Systems | Audio trigger listens to |
| --- | --- | --- | --- |
| VST3 | `Ducker.vst3` | macOS, Linux, Windows | Stereo sidechain |
| CLAP | `Ducker.clap` | macOS, Linux, Windows | Stereo sidechain |
| LV2 | `Ducker.lv2` | macOS, Linux, Windows | Stereo sidechain |
| Audio Unit | `Ducker.component` | macOS | Main input only |

## Install

Download the [latest release](https://github.com/HelgeSverre/ducker/releases/latest)
for macOS, Linux x86-64 or Windows x86-64. Extract it and copy the entire
bundle for your format to the matching folder.

| System | VST3 | CLAP | LV2 | Audio Unit |
| --- | --- | --- | --- | --- |
| macOS | `~/Library/Audio/Plug-Ins/VST3` | `~/Library/Audio/Plug-Ins/CLAP` | `~/Library/Audio/Plug-Ins/LV2` | `~/Library/Audio/Plug-Ins/Components` |
| Linux | `~/.vst3` | `~/.clap` | `~/.lv2` | — |
| Windows | `%LOCALAPPDATA%\Programs\Common\VST3` | `%LOCALAPPDATA%\Programs\Common\CLAP` | `%APPDATA%\LV2` | — |

The macOS build supports Intel and Apple silicon. The VST3, CLAP and Audio Unit
bundles are signed ad hoc. The release workflow skips notarisation.

Rescan plugins in your DAW and look for **Ducker** under audio effects.

## Quick start

1. Insert **Ducker** on a track with a sustained bass or pad. Start playback.
2. Choose **Classic Pump**. In **Sync** mode at **1/4**, the track dips and swells on every beat. You can try this without a kick track.
3. Turn **DEPTH** down from 100% to 30%. The timing stays the same and the dip gets shallower.

For a kick that falls between beats, send the kick track to Ducker’s sidechain
and choose **Kick Follower**. Set **THRESH** so each hit starts the curve.
Use VST3, CLAP or LV2 for this routing.

## Controls

### Trigger

| Trigger | What starts the curve |
| --- | --- |
| **Sync** (default) | Follows the host position and repeats at the current tempo, even when playback stops. |
| **MIDI** | A note starts one cycle. The curve stays at its last point until the next note. |
| **Audio** | A signal crossing **THRESH** starts one cycle. It must fall 3 dB below the threshold and at least 30 ms must pass before it can trigger again. |

Click [**RATE**](docs/screenshots/ducker-list.png) to choose a cycle length or use the
arrows to step through the divisions. It defaults to 1/4. The options are
1/1, 1/2, 1/4., 1/2T, 1/4, 1/8., 1/4T, 1/8, 1/8T, 1/16, 1/16T and 1/32.
**THRESH** ranges from −60 to 0 dB and defaults to −24 dB.

### Curve, bands and output

| Control | Range or values | Default | What it does |
| --- | --- | --- | --- |
| **DEPTH** | 0–100% | 100% | At full depth the bottom of the curve means silence. At 50% it means half the level. |
| **SMOOTH** | 0–100% | 20% | Rounds corners with a time constant from 0.5 to 40 ms. |
| **OFFSET** | −50 to +50 ms | 0 ms | Moves the curve in time. Only Sync can start before the trigger. |
| **SPLIT** | 20–1,000 Hz | 120 Hz | Sets the boundary between bands. |
| **HIGH** | 0–100% | 100% | Determines how much of the gain change reaches the high band. |
| **MONO LOW** | Off, On | Off | Removes the stereo difference below the split. |
| **PHASE** | Minimum, Linear | Minimum | Chooses the [filter and latency](#dsp). |
| **MIX** | 0–100% | 100% | Sets the processed share of the output. |
| **LISTEN** | Output, Removed | Output | Selects the result or the part the effect took away. |

Choose one of the eight shapes or draw up to 16 points. **SPLIT** becomes available when **HIGH** is below 100% or **MONO LOW** is on.

### The display

The plot covers one cycle. The yellow line is the low band and the grey line
is the high band. At **HIGH** 100% they overlap. The dark bars show input
peaks and the light bars show output peaks, or the removed signal if selected.
The vertical line tracks the current position. If the host runs the editor in
another process, the bars and position line disappear.

| Action | Result |
| --- | --- |
| Double-click an empty spot or an interior square | Add or remove a point. The two endpoints stay in place horizontally. |
| Drag a square | Move the point between its neighbours. **Snap** uses 1/16 of the cycle and 1/8 of the level. Hold Shift to ignore the grid. |
| Drag a ring up or down | Bend the segment. Double-click to straighten it. |
| Drag in the band column | Move the split frequency. |
| Drag a knob up or right, or scroll | Change the value. Hold Shift for fine adjustments. |
| Double-click a knob or its value | Reset the knob, or type a value. Enter accepts it and Escape cancels. |
| Press an arrow key | Adjust the last knob you clicked. Shift increases the step to 10%. |

Editing a factory shape creates a copy. The shape buttons go dark and the
session saves your curve. The header also offers 100%, 150% and 200% sizes
and a bypass button that glows yellow while processing.

### MIDI and automation

Choose **Note Duck** and send a MIDI note for each dip. Each note starts one
cycle. **PHASE** and **LISTEN** (called **Monitor** in the host) are excluded
from automation.

See the [parameter map](#parameters-and-automation), [MIDI messages](#midi) and [presets and file format](#presets-and-state).

## How it works

```text
Sync, MIDI or audio → curve → smoothing → gain for each band
Stereo input → optional band split → apply gain → mix → stereo output
```

With **HIGH** at 100% and **MONO LOW** off, Ducker skips the split.
When the split is active, **Minimum** adds no latency. **Linear** adds
4,608 samples at 48 kHz, or 96 ms.

### Repository layout

See the [DSP equations](#dsp) for the signal path.

<details>
<summary>Source files and saved session compatibility</summary>

| Path | Purpose |
| --- | --- |
| `dsp/curve.h` | Nodes, factory shapes, lookup table and curve serialisation. |
| `dsp/width_filter.h`, `dsp/linear_phase.h` | Minimum-phase split, FIR design and convolution. |
| `plugin/DuckerDSP.hpp`, `plugin/DuckerPlugin.cpp` | Processor and host integration. |
| `plugin/Parameters.hpp`, `plugin/Presets.hpp` | Parameter definitions, factory programs and preset files. |
| `plugin/DuckerShared.hpp`, `plugin/DuckerUI.cpp`, `plugin/DuckerUIModel.hpp` | Measurements, editor and layout. |
| `plugin/ui/`, `assets/ui/runtime/` | Drawing, gestures and embedded fonts. |
| `tests/`, `tools/` | Tests, framework patches, screenshots and validation. |

Preserve existing parameter IDs, names, ranges and order. Append new entries to
`ParameterId`, `kPrograms` and `kRates` because saved sessions depend on their indices.

</details>

## Build

Install CMake 3.15 or newer, Ninja, a C++17 toolchain, Python 3 and
[`just`](https://github.com/casey/just). The first CMake run downloads a pinned copy of DPF.

<details>
<summary>Platform dependencies and build options</summary>

- On Windows, use PowerShell and MinGW-w64. Make `gcc`, `g++` and `ninja` available on `PATH`.
- On Debian and Ubuntu, install `pkg-config`, `libx11-dev`, `libxext-dev`, `libxrandr-dev`, `libxcursor-dev`, `libgl1-mesa-dev` and `libdbus-1-dev` for the editor.
- On a build machine without an audio backend, set `DUCKER_CMAKE_FLAGS` to `-DDUCKER_BUILD_STANDALONE=OFF` to omit the standalone preview.

`DUCKER_BUILD_DIR`, `DUCKER_OUTPUT_DIR` and `DUCKER_BUILD_TYPE` override the
default build directory, output directory and configuration.

</details>

From the [source checkout](https://github.com/HelgeSverre/ducker), run

```sh
just build
just test
```

The bundles go to `output/`. Run `just install` to copy them to the folders
above or `just ui` to hear a built-in test signal. The standalone preview is
available from source.

<details>
<summary>Verification and releases</summary>

Run `just --list` to see the recipes for the current system.

| Command | Purpose |
| --- | --- |
| `just test` | Build and run the tests. |
| `just warnings` | Check the headers with strict compiler warnings. |
| `just screenshots` | Capture editor states on macOS and Linux. |
| `just display-test` | Check display scaling on macOS and save each result. |
| `just validate` | Validate LV2 on Linux and macOS. On macOS this also installs the plugin and runs auval. |
| `just validate-hosts` | Install the plugins on macOS or Linux and run available pluginval and CLAP checks. |
| `just clean` | Delete the build and output directories. |

On macOS, create a notary profile once with `xcrun notarytool store-credentials <profile>`.

The [build workflow](.github/workflows/build.yml)
packs one archive per system. A version tag must match the project version
in `CMakeLists.txt`. A suffix marks a prerelease.

For separate Developer ID builds on macOS, `just sign "<identity>"` signs the
bundles and `just notarize <profile>` sends them to Apple and staples the
tickets. The profile must already exist in the keychain.

</details>

## References

[Parameters and automation](#parameters-and-automation) · [MIDI](#midi) · [Presets and state](#presets-and-state) · [DSP](#dsp) · [Sources](#sources)

### Parameters and automation

Ducker exposes 14 parameters. **PHASE** changes latency and **LISTEN** selects
the monitor signal. Both are excluded from automation. The host calls
**LISTEN** *Monitor* and **THRESH** *Threshold*.

<details>
<summary>All 14 parameters</summary>

IDs are the zero-based parameter indices. Keys are the parameter symbols. Selector values appear in index order, starting at zero.

| ID | Parameter | Key | Range or values | Default | Automation |
| ---: | --- | --- | --- | --- | --- |
| 0 | Depth | `depth` | 0 to 100% | 100% | Yes |
| 1 | Smooth | `smooth` | 0 to 100% | 20% | Yes |
| 2 | Offset | `offset` | -50 to 50 ms | 0 ms | Yes |
| 3 | Rate | `rate` | 1/1, 1/2, 1/4., 1/2T, 1/4, 1/8., 1/4T, 1/8, 1/8T, 1/16, 1/16T, 1/32 | 1/4 | Yes |
| 4 | Trigger | `trigger` | Sync, MIDI, Audio | Sync | Yes |
| 5 | Shape | `shape` | Pump, Fast, Slow, Linear, Gate, Hold, Double, Sine, Custom | Pump | Yes |
| 6 | Split | `split` | 20 to 1000 Hz | 120 Hz | Yes |
| 7 | High | `high` | 0 to 100% | 100% | Yes |
| 8 | Mono Low | `mono_low` | Off, On | Off | Yes |
| 9 | Phase | `phase` | Minimum, Linear | Minimum | No |
| 10 | Mix | `mix` | 0 to 100% | 100% | Yes |
| 11 | Monitor | `monitor` | Output, Removed | Output | No |
| 12 | Bypass | `dpf_bypass` | Off, On | Off | Yes |
| 13 | Threshold | `threshold` | -60 to 0 dB | -24 dB | Yes |

</details>

### MIDI

| Message | Channel | Behaviour |
| --- | --- | --- |
| Note on, velocity 1–127 | 1–16 | In **MIDI** mode, start one cycle at the note’s sample position. Any pitch works. |
| Note off or note on with velocity 0 | 1–16 | Leave the running curve alone. |

For **Note Duck**, route the MIDI track to Ducker’s MIDI input. Adjust **RATE**
to set the cycle length. The curve waits at its final point until the next note.

### Presets and state

Click the preset name to [open the list](docs/screenshots/ducker-presets.png).
The arrows move between factory presets. A preset stores the curve and all
settings except **Bypass** and **LISTEN**. The name changes to **Custom**
when you edit a setting.

<details>
<summary>All 16 factory presets</summary>

| Preset | What to listen for |
| --- | --- |
| Classic Pump | A dip on every beat. This is the default. |
| Sub Duck | Only the bass below 150 Hz ducks. That band becomes mono. |
| Clean Sub Duck | A 100 Hz split with linear phase and a mono low band. |
| Tight Kick | A short dip with 35% as much ducking in the high band. |
| Early Duck | The level starts to drop 12 ms before the beat. |
| Soft Glue | Gentle edges with 30% depth. |
| Long Tail | The sound stays quiet briefly and recovers over the beat. |
| Half Time Swell | A slow rise over half a note. |
| Triplet Pump | A dip on every quarter-note triplet. |
| Offbeat Gate | The gate closes on the beat and opens on the offbeat. |
| Gallop Gate | The gate opens for two sixteenths, closes for one and opens for one. |
| Stairs | The level falls in four steps over a bar. |
| Saw Chop | The level drops over each eighth note. |
| Tremolo | A sine wave varies the level by 60% every sixteenth. |
| Kick Follower | The audio trigger follows peaks in the sidechain, or the main input in AU. |
| Note Duck | Each MIDI note starts a dip. |

</details>

<details>
<summary>Preset file format and a complete JSON example</summary>

Use **Save…** and **Open…** in the preset list to exchange settings between
formats. The file name becomes the preset name. The host can also store the
same state in its own preset format.

For example, **Long Tail** uses the following JSON.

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

The `rate`, `trigger`, `shape` and `phase` values are zero-based indices. Each
point gives position, level and tension. Ducker uses these points for shape 8
(Custom). Missing parameters fall back to their defaults and unknown keys are
ignored.

</details>

### DSP

- **Minimum phase** uses four stages. Both bands share the same phase and contribute equally at the crossover. Their sum has an allpass response with no added latency.
- **Linear phase** uses a symmetric FIR filter with the same magnitude response. Latency is 4,608 samples at 44.1 and 48 kHz and doubles with each doubling of the sample rate.

<details>
<summary>Gain equations and mid/side processing</summary>

The curve returns a level from 0 to 1. A one-pole low-pass filter smooths
that value to give `c`. With the percentage controls expressed as fractions,
the two gains are

```text
low gain  = 1 - Depth × (1 - c)
high gain = 1 - Depth × High × (1 - c)
```

Ducker converts left and right to mid and side, splits both at the crossover,
then combines the bands. **MONO LOW** removes the low side component when on.

```text
mid  = high gain × mid high  + low gain × mid low
side = high gain × side high + low gain × (1 - Mono Low) × side low
```

With **HIGH** at 100% and **MONO LOW** off, the gains match and the split
drops out of the signal path. In that case, setting **DEPTH** or **MIX** to
zero preserves the input bit for bit.

</details>

### Sources

| Source | What it documents |
| --- | --- |
| [Monolizer crossover](https://github.com/HelgeSverre/monolizer/blob/cdfae897a2fcbda665e0a0696878ed15654b118e/dsp/width_filter.h) | The four-stage split used to control the two bands independently. |
| [Ducker parameters and presets](plugin/Parameters.hpp) | Parameter indices, symbols, defaults, automation flags and factory settings. |
| [Ducker preset reader and writer](plugin/Presets.hpp) | JSON fields and handling of custom curves. |
| [Host integration](plugin/DuckerPlugin.cpp) and [signal processor](plugin/DuckerDSP.hpp) | MIDI triggers, audio routing and the per-band gains. |

## Licence and credits

Ducker uses the [MIT licence](LICENSE). It uses [DPF](https://github.com/DISTRHO/DPF)
under the ISC licence. [Schibsted Grotesk](assets/ui/ui-font-OFL.txt)
and [JetBrains Mono](assets/ui/ui-mono-OFL.txt)
use the SIL Open Font License.
