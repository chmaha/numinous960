# Numinous960 notes

JUCE VST3 / CLAP convolution reverb made from Fabled480 1.0.1: the same DSP, post-chain and window, playing Vapor960 only.

## Layout

- `src/concert7/` Concert7's DSP as in Sublime7, with one addition: `designIR` and `prepareSourceTake` take a stop check, so a long preset (Endless Tail, 30 s) can be left at once. Its second-bank, Nonlin and timed VLF code is unused here.
- `src/vapor/` the generator from `vapor-dev/generator` (reads data file version 2), unchanged. `resources/vapor/Vapor960.irdata` is the data file.
- `src/numinous/Library.*` the preset list, in data file order. The id is `V960/` + the preset's seed in hex, so renaming a preset keeps sessions working. Sessions also store the name, only for the message when a preset is missing.
- `src/numinous/PresetTable.*` the default preset, the 32 early pattern donors (by seed, shortest early part first) `PresetDecays.inc`, each preset's own reverb time, and `PresetLevels.inc`, each preset's gain. Make the last two again when the data file changes: `numinous960-dev vapor table` and `numinous960-dev vapor trims`, keeping the lines with braces.
- `src/numinous/VaporSource.*` one take (`VaporBank`) and takes 2 to 8 in the background (`VaporTakes`). `VaporPack.*`, `PackBuilder.*` the `.irpack` file.
- `src/plugin/` processor, parameters, shared state, editor glue. `src/gui/` the window.
- `tools/title.py` draws the title outlines into `src/gui/title.inc` (needs fonttools and uharfbuzz).

## Level and rate

Presets are generated at the host rate up to 48 kHz; above that at 48 kHz, then resampled. Level: samples x 48000 / rate, the preset's `masterDb`, -19.3 dB for the set (`kSetLevelDb`), and the gain in `PresetLevels.inc`. `masterDb` keeps the original unit's levels, 31 dB apart; the gains bring every preset to the same loudness for pink noise (-1.9 dB, K-weighted, take 1), which is closer to music than white noise. A preset is never turned down below -12 dB for white noise, so Deep Bass Hall, which is nearly all bass, stays louder than the rest on pink noise. `vapor loudness` lists and checks them.

## Differences from Sublime7

- Decay Time starts at the preset's own time and goes down to 0.02 s (a few presets are very short). The table holds the time at 48 kHz, so the knob shows the same value at every rate. Endless Tail measures 36 s; its table entry is 30 s, the end of the knob, and it plays unchanged there.
- Very Low Freq: 0 dB is the preset unchanged, range Off, -20 to +10 dB.
- Pattern: the donor's early part is scaled to the energy of the preset's own.
- No captures, no factory table, no welcome screen. A small panel asks for the data file when it is missing or damaged.
- Nine colours for the twelve sections (`kAccents` in `AmbienceGui.cpp`, Radix Colors 3.0.0 step 11, dark and light); numbered sections share one. None is used by Sublime7 or Fabled480.

## Motion

`src/numinous/Motion.*` runs on the late stream only, before the ducker, so Depth above 0 splits the late reverb off as the Late ducker does. Four allpass filters in series per channel (Schroeder 1962), with their delays moved along random curves (Dattorro, "Effect Design", JAES 1997) taken from Concert7's `RandomLfo`. Spin is the rate of the curves, Wander their range in ms, Depth the allpass coefficient from 0.88 (almost still) to 0.45. The allpass form is the energy-preserving one, and the delays are read with a 16-tap windowed sinc, so tone, level and decay stay as they are. Each speaker pair has its own curves; a mono pair moves together. Presets start at 0.5 Hz, 1 ms and 25 %, so the late reverb is normally split off. `numinous960-dev motion` checks it; the checks that compare with a designed response run with it off (`motionForChecks`).

## Data file lookup

`Shared::findVapor`: `NUMINOUS960_VAPOR` / `NUMINOUS960_PACK` (a file, or `off`), the saved path, the data folders (beside the plugin, `~/.local/share/Numinous960` and so on), Downloads. `NUMINOUS960_PACK_TARGET` moves the file the pack is written to. The pack is only used with the data file it was made from, at every rate: it holds the same 48 kHz takes that would be generated.

## Checks

Build `Numinous960Dev`, then run `numinous960-dev` with: `plugin`, `gui`, `surround`, `sursweep --quick`, `weave`, `eq`, `live`, `blocks`, `vst3 --path`, `start --data file` (needs `NUMINOUS960_VAPOR=off`), and `vapor` with `names`, `loudness`, `levels`, `patterns`, `tail`, `play`, `offline`, `damaged`, `pack`, `build`, `renew` or `gui`. Set `HOME` to a scratch folder so your own settings stay as they are.

## Installers

`.github/workflows/release.yml` builds Linux (ubuntu-22.04), Windows (windows-2022, NSIS) and macOS (macos-15, universal, `.pkg`) on a pushed tag `v*` and uploads them to a draft release; a manual run keeps them as workflow artifacts. The Linux job runs `Numinous960Dev start` without the data file. `installer/package.sh linux|windows|macos <Release artefacts> <out>` makes one installer, `installer/release.sh` the local fallback from cross builds. All carry `Vapor960.irdata`, LICENSE.txt, THIRD_PARTY_NOTICES.md, licences/ and the manual.

## Website

`docs/index.html` is the GitHub Pages site. Its pictures, in `docs/img/<colour>`, come from `numinous960-dev site`, saved as WebP; the `panel-` ones are the lower part, from y = 618.

## Manual

docs/manual/manual.src.html + manual.css -> `sh tools/manual.sh` (WeasyPrint) -> docs/Numinous960-Manual.pdf. The pictures in docs/img come from `numinous960-dev gui --scale 1.5`. docs/img/num.png is League Spartan Bold.
