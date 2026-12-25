# OtokiriScope

[日本語](README.md) | [English](README.en.md)

[![Release](https://img.shields.io/github/v/release/SagyouDarui900/OtokiriScope)](https://github.com/SagyouDarui900/OtokiriScope/releases)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)

**OtokiriScope** is a 64-bit VST3 plugin for Windows that extracts or removes parts of a stereo audio signal by position (left/right), frequency band, and depth (Mid/Side ratio).

It is a new implementation for DAW (Digital Audio Workstation) environments, based on the two-screen operation design of the audio separation software "Otokirisu V1.0" ((C) 2009 TODAKEN), released in 2009.

Complex spectral masking with a 4096-point short-time Fourier transform (STFT) and a frequency smoothing filter make it possible to transcribe by ear, extract specific instruments, and remove vocals (karaoke) in real time.

- **Format**: VST3 (64-bit)
- **OS**: Windows 10 / Windows 11 (64-bit)
- **Framework**: JUCE 8
- **Version**: 1.1.1
- **License**: GPLv3

## Features

- **Two-screen spectrogram analysis**
  - **Position screen (L - Center - R)**: A heat map of the position estimated from the left/right amplitude difference and the energy distribution per frequency.
  - **Depth screen (F - B)**: The diffusion of the sound estimated from the energy ratio of the Mid and Side signals (Direct/Front to Diffuse/Back).
- **STFT complex spectral masking**
  - 4096-point FFT with 75% overlap (hop size 1024 samples, Hann window) and overlap-add synthesis (OLA).
  - **3-tap frequency smoothing**: Reduces gain differences between frequency bins and suppresses musical noise (discontinuous residual sound) that tends to occur in spectral editing.
  - **Hermite (Smoothstep) interpolation**: Attenuates the gain smoothly at the selection borders to reduce quality loss from steep cuts.
  - **Edge bypass**: Prevents attenuation at the edges when the selection width is at maximum, with bypass processing over the full band and full position range.
  - **Volume smoothing**: Applies linear interpolation when the output volume slider changes, preventing zipper noise (clicks from abrupt volume changes).
- **Presets and A/B comparison**
  - Presets for vocal extraction (Center), vocal removal (inverted), bass, guitar (L/R), drums/snare, high arpeggios, and more.
  - Slot A / Slot B hold two settings for comparison listening.
- **Mouse operation**
  - Drag inside the rectangle to move it; drag its edges to resize it.
  - Double-click or use the maximize buttons to switch between full range and the previous state.
  - **Shift key**: Movement slows to 0.2x for fine adjustment.
- **Performance design**
  - A precomputed 256-entry lookup table (LUT) for heat map color conversion reduces drawing load.
  - Enabling "No Visual" stops spectrogram drawing to reduce load.
- **DAW integration**
  - Displays the host DAW tempo (BPM), time signature, timecode, bar count, and playback state.
  - Issues automation gestures (start/end) during mouse parameter operation.

## System Requirements

- **OS**: Windows 10 / 11 (64-bit)
- **Format**: VST3 (64-bit)
- **Sample rates**: 44,100 Hz / 48,000 Hz / 88,200 Hz / 96,000 Hz, etc.
- **I/O**: Stereo in/out (stereo downmix output to mono tracks is supported)
- **Tested DAW**: Cockos REAPER 7.x (operation in other VST3 hosts is untested)

## Operation

```text
+------------------------------------------------------------------------+
| OtokiriScope                                                           |
+------------------------------------+-----------------------------------+
|          [ Position screen ]       |          [ Depth screen ]         |
|  20k +---------------------------+ |  20k +--------------------------+ |
|  10k |                           | |  10k |                          | |
|   1k |   [ Extraction area ]     | |   1k |   [ Extraction area ]    | |
|  100 |                           | |  100 |                          | |
|   20 +---------------------------+ |   20 +--------------------------+ |
|      L            C            R   |      F            50%         B   |
+------------------------------------+-----------------------------------+
| Freq: 200 Hz - 8.0 kHz | Position: Center | Depth: 50% (width 100%)    |
+------------------------------------------------------------------------+
| [Pos Max]  [Pos Center]  [Freq Max]           [Depth Max]              |
|                                                                        |
| Amount     [======== ]    Volume     [==========]   [ ] Pos Lock       |
| Softness   [==       ]    Pos Scale  [=====     ]   [ ] Freq Lock      |
| Reverb     [         ]    Color      [=====   ]   [ ] Invert Area    |
|                                                     [ ] No Visual      |
| 44100 Hz   [Start]  [Play/Stop]  [Slot A]   120.0 BPM (4/4)  Playing   |
+------------------------------------------------------------------------+
```

### Screen operation

- **Move the extraction area**: Left-drag inside the selection frame.
- **Resize the extraction area**: Left-drag the four sides or four corners of the selection frame.
- **Fine adjustment**: Drag while holding the **Shift key** to slow the change rate to 0.2x.
- **Maximize / restore**:
  - Double-click inside a screen to switch between maximized and the previous size.
  - The `[Pos Max]`, `[Pos Center]`, `[Freq Max]`, and `[Depth Max]` buttons below do the same.

### Transport display

The `[Start]` and `[Play / Stop]` buttons at the bottom only display the host state. The plugin UI cannot control playback or stop in the host DAW; use the DAW for that.

## Parameters

### Extraction area (rectangle operation)

Operated with the extraction-area rectangles on the position and depth screens.

| Parameter | Range | Default | Description |
|---|---|---|---|
| `Position Centre` (`positionCentre`) | -1 to 1 | 0 | Position center of the extraction area (-1 is left, 0 is center, 1 is right). |
| `Position Width` (`positionWidth`) | 0.05 to 1 | 0.55 | Width of the extraction area in the position direction. |
| `Frequency Centre` (`frequencyCentre`) | 0 to 1 | 0.5 | Frequency center of the extraction area (log scale). |
| `Frequency Width` (`frequencyWidth`) | 0.02 to 1 | 0.67 | Width of the extraction area in the frequency direction. |
| `Depth Centre` (`depthCentre`) | 0 to 1 | 0.5 | Depth center of the extraction area. |
| `Depth Width` (`depthWidth`) | 0.02 to 1 | 1 | Width of the extraction area in the depth direction. At the default, all depths pass. |

### Sliders

| Parameter | Range | Default | Description |
|---|---|---|---|
| `Output Volume` (`outputVolume`) | 0 to 1 | 1 | Adjusts the final output gain of the plugin. |
| `Extraction Amount` (`extractionAmount`) | 0 to 1 | 1 | Adjusts the depth of the extraction effect. 1.0 applies it fully; 0.0 passes the original sound. |
| `Mask Softness` (`maskSoftness`) | 0 to 1 | 0.15 | Adjusts the attenuation width at the mask borders to soften interruptions in the sound. |
| `Position Scale` (`positionScale`) | 0 to 1 | 0.5 | Adjusts the display resolution near the center or the ends of the position screen (0.5 is linear; above 0.5 expands the center area). |
| `Colour Scale` (`colourScale`) | 0 to 1 | 0.5 | Adjusts the brightness sensitivity of the heat map. |
| `Reverb Reduction` (`reverbReduction`) | 0 to 1 | 0 | Attenuates diffuse components on the Back side of the depth range. |

### Checkboxes

| Parameter | Range | Default | Description |
|---|---|---|---|
| `Position Lock` (`positionLock`) | On / Off | Off | Restricts movement and width changes in the position direction (horizontal). |
| `Frequency Lock` (`frequencyLock`) | On / Off | Off | Restricts movement and bandwidth changes in the frequency direction (vertical). |
| `Invert Area` (`invertArea`) | On / Off | Off | Attenuates inside the selection frame and passes the sound outside it (for vocal cancellation, etc.). |
| `No Visual` (`noVisual`) | On / Off | Off | Stops spectrogram drawing updates to reduce CPU load. |

## Presets

| Preset | Purpose |
|---|---|
| Vocal Extract (Center 220Hz-8kHz) | Extracts 220 Hz to 8 kHz at the center position. |
| Vocal Cut / Karaoke (Invert Center) | Removes 220 Hz to 8 kHz at the center position by inversion. |
| Bass Extract (Center 30Hz-320Hz) | Extracts 30 Hz to 320 Hz at the center position. |
| Guitar L (Left 150Hz-6.5kHz) | Extracts 150 Hz to 6.5 kHz at the left position. |
| Guitar R (Right 150Hz-6.5kHz) | Extracts 150 Hz to 6.5 kHz at the right position. |
| Drum / Snare (120Hz-12kHz) | Extracts 120 Hz to 12 kHz. |
| High / Arpeggio (1.2kHz-Nyquist) | Extracts from 1.2 kHz to the Nyquist frequency. |
| Ultra High / Air (3.5kHz-Nyquist) | Extracts from 3.5 kHz to the Nyquist frequency. |
| All-Pass Reset | Returns to a state that passes the full band and full position range. |

## Installation and Build

### Installation

1. Download `OtokiriScope.zip` from [Releases](https://github.com/SagyouDarui900/OtokiriScope/releases) and extract it.
2. Place the extracted `OtokiriScope.vst3` folder in `C:\Program Files\Common Files\VST3\`.
3. Start (or restart) your DAW and rescan plugins.

### Build

Requirements:

- Windows 10 / 11 (64-bit)
- Visual Studio 2022 (Desktop development with C++)
- CMake 3.22 or later
- Git

```powershell
# 1. Clone the repository
git clone https://github.com/SagyouDarui900/OtokiriScope.git
cd OtokiriScope

# 2. Generate the CMake project (JUCE 8.0.10 is fetched automatically)
cmake -B build -G "Visual Studio 17 2022" -A x64

# 3. Release build
cmake --build build --config Release --target OtokiriScope_VST3
```

After the build, the artifact is generated at `build/OtokiriScope_artefacts/Release/VST3/OtokiriScope.vst3`.
(When run with administrator privileges, it is copied automatically to `C:\Program Files\Common Files\VST3\OtokiriScope.vst3`.)

## Technical Notes

### Algorithm characteristics and limitations

This plugin estimates position from the amplitude difference between the left and right channels, and depth (diffusion) from the amplitude ratio of Mid (L+R) and Side (L-R).
It does not analyze phase differences or cross-correlation, so the intended separation may not be obtained for the following sources.

- Tracks whose left and right phases are inverted
- Tracks containing much wide stereo reverb (ambience)
- Cases where the bands of several instruments placed at the center overlap

### Directory layout

```text
OtokiriScope/
├── CMakeLists.txt            # JUCE 8 CMake build script
├── DESIGN.md                 # Design document for internals and signal processing
├── LICENSE                   # GPLv3 license text
├── README.md                 # This document (Japanese)
├── README.en.md              # Documentation (English)
├── Resources/                # Logo image and bundled fonts (OFL 1.1)
├── Tests/
│   └── OtokiriProcessorTest.cpp # DSP, state persistence, and latency tests
└── Source/
    ├── PluginProcessor.h     # AudioProcessor definition, STFT buffer management
    ├── PluginProcessor.cpp   # DSP implementation, spectral mask, DAW sync
    ├── PluginEditor.h        # AudioProcessorEditor definition, UI state
    ├── PluginEditor.cpp      # UI drawing, heat map generation, mouse handling
    └── ui/
        └── OtokiriTheme.h    # Theme colors and font definitions
```

## Notes

- This plugin was created with the support of generative AI. Support for environment-specific issues and feature requests may not be possible. Pull requests for bug fixes are welcome.
- The creator is not responsible for any damage or problems arising from the use of this software.
- The only tested DAW is Cockos REAPER 7.x. Operation in other VST3 hosts is untested.
- Separation results vary with the position and phase conditions of the source. See "Technical Notes" for details.

## Credits

- **Original concept**: [Otokirisu V1.0](https://www.vector.co.jp/soft/winnt/art/se481068.html) (C) 2009 TODAKEN. This plugin is designed after the screen layout and operation design of "Otokirisu V1.0" by TODAKEN. There is no direct relationship with the original author or related parties.
- **Audio framework**: [JUCE 8](https://juce.com/) (GPLv3)
- **Fonts**: Chakra Petch, Encode Sans Expanded, RocknRoll One (all SIL Open Font License 1.1; license texts are bundled in `Resources/Fonts/`)

## License

This software is released under the [GNU General Public License v3.0 (GPLv3)](LICENSE) (Copyright (c) 2026 🈂️行).

- **Source code**: GPLv3 ([LICENSE](LICENSE))
- **JUCE 8**: GPLv3
- **Bundled fonts**: SIL Open Font License 1.1 (see the license texts in `Resources/Fonts/`)
