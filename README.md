# Kern-PEQ1 — Tube Program Equalizer

![Kern-PEQ1](images/peq1.png)

**Kern-PEQ1** is an equalizer plug-in in the spirit of the classic passive tube program equalizers of the 1950s:
a passive LC network followed by a tube make-up amplifier and an output transformer. Broad, gentle boosts,
the famous trick of boosting and cutting the low end at the same time, silky highs and warm tube saturation.

Version **1.0.2** · sound model 20 · VST3, AU and CLAP · macOS 11+ (Apple Silicon and Intel), Linux x86_64, Windows 10/11 x64 (beta)

## Features

**Equalizer**
- **Low Frequency**: 20 / 30 / 60 / 100 Hz, with **Low Boost** and **Low Atten** (0–10). Boost and cut at the same
  frequency can be used together: a boost with a dip just above it is the classic move for a tight, solid low end.
- **High Frequency**: boost at 3 / 4 / 5 / 8 / 10 / 12 / 16 kHz with **Bandwidth** (bell width), plus **High Atten**
  with its own cut frequency, **Atten Sel**: 5 / 10 / 20 kHz.
- **Output** ±12 dB, **EQ In** (bypasses the EQ network while the tube stage stays in circuit), **Power**.

**Tube stage**
- **Drive** −12…+24 dB sets how hard the tube stage is driven. 0 (center detent) is the stock behaviour; turn left
  for a cleaner sound, right for more and more saturation, up to obvious tube overdrive at +24. Output level is
  compensated automatically, so the knob changes the character, not the loudness.
- The whole chain (tube, transformer, saturation and their time constants) is modelled as one circuit. Harmonics
  depend on level, frequency and knob settings, just like on real hardware.

**Beyond the original circuit**
- **Mix** 0–100 %: parallel processing. The dry signal is latency-aligned, so there is no comb filtering.
- **Stereo / Mid / Side / Left / Right**: process only the selected part of the stereo signal.
- **Spectrum**: input and output analyzer with the resulting EQ curve drawn on top.
- **Harmonics**: live H2–H7 and THD meter for the tube stage.
- **Quality** (host parameter): **Live** is the default, about 1 % of one CPU core; **Render** is even more accurate,
  for the final export.

**Reliability**
- Saved projects always sound the same: the model version is stored in the project, and updates never change it.
- No clicks when turning knobs or automating, correct latency compensation, 44.1–192 kHz.
- Checked with pluginval (strictness 10) and auval.

## Installation

| System | Guide | Download |
|---|---|---|
| macOS 11+ | [docs/install-macos.md](docs/install-macos.md) | [Kern-PEQ1-1.0.2-macOS.zip](https://github.com/Zhekich123/peq1/releases/download/v1.0.2/Kern-PEQ1-1.0.2-macOS.zip) |
| Windows 10/11 x64 (beta) | [docs/install-windows.md](docs/install-windows.md) | [Kern-PEQ1-1.0.2-Windows-x64.zip](https://github.com/Zhekich123/peq1/releases/download/v1.0.2/Kern-PEQ1-1.0.2-Windows-x64.zip) |
| Linux x86_64 | [docs/install-linux.md](docs/install-linux.md) | [Kern-PEQ1-1.0.2-Linux-x86_64.zip](https://github.com/Zhekich123/peq1/releases/download/v1.0.2/Kern-PEQ1-1.0.2-Linux-x86_64.zip) |

The Windows version is a beta: please report problems in [Issues](https://github.com/Zhekich123/peq1/issues).

Mac in short: `Kern-PEQ1.component` → `~/Library/Audio/Plug-Ins/Components/`, `Kern-PEQ1.vst3` →
`~/Library/Audio/Plug-Ins/VST3/`, then remove the quarantine flag (see the guide). In your DAW: **Kernlab → Kern-PEQ1**.
Updating from 1.0.0: the plug-in was called `peq1` before, delete the old `peq1` files.

## Building from source

The code is open: see [docs/building.md](docs/building.md) for macOS, Windows and Linux. How the model works is
described in [pteq/docs/model.md](pteq/docs/model.md), and the sound version history is in
[pteq/CHANGELOG.md](pteq/CHANGELOG.md).

## License

Copyright © 2026 Kernlab.

Kern-PEQ1 is free software: you can redistribute it and/or modify it under the terms of the
**GNU Affero General Public License version 3** (see [LICENSE](LICENSE)). It comes with no warranty.

Uses JUCE (AGPLv3), chowdsp_wdf (BSD-3-Clause), clap-juce-extensions (MIT), Catch2 (BSL-1.0).
VST is a trademark of Steinberg Media Technologies GmbH. Audio Unit, macOS and Logic Pro are trademarks of Apple Inc.

## Feedback

Tell us which DAW and what material you tried it on, what you liked and what you didn't. Reports of clicks, hangs
and crashes are especially welcome.
