# Numinous960

**A free true stereo and surround convolution reverb with Weave**, VST3 and CLAP (plus AU on macOS), for Linux, macOS and Windows, playing 115 presets based on measurements of 960L impulses.

![Numinous960](docs/img/numinous960.png)

**[Website](https://chmaha.github.io/numinous960/)** · **[PDF manual](https://chmaha.github.io/numinous960/Numinous960-Manual.pdf)**

The presets are **[Vapor960](https://chmaha.github.io/vapor/)**, based on measurements of 960L impulses. No audio is stored: the plugin generates each preset from one 11 MB data file when you choose it.

**Weave: convolution that is never the same twice.** Every preset has eight takes that differ slightly; the movement between them is borrowed from other reverbs. Weave moves between them, early reflections and tail together, crossfading to a random one each second. It is always on; Low CPU turns it off.

## Presets

Twelve sections in nine colours: Halls 1 and 2, Stage and Hall, Chambers, Stage and Chamber, Rooms, Plates 1 and 2, Ambience, Effect Spaces, and Real Places 1 and 2.

## Controls

The same as Sublime7 and Fabled480, plus Motion:

- **Decay Time**, 0.02 to 30 s, with low and high multipliers. It starts at the preset's own time; double-click to return to it.
- **Early / Late** balance, 32 early-reflection **patterns**, separate roll-offs, and pre-delay with tempo sync.
- **Very Low Freq**: the reverb below about 80 Hz (Off, -20 to +10 dB; 0 dB is the preset unchanged).
- **Delay** copies feeding the late reverb, free or synced to the tempo.
- **Ducker** on the tail or the whole reverb, from the main input or the sidechain.
- **Motion**: Spin, Wander and Depth add slow random movement to the tail. On gently by default; Depth at 0 turns it off.
- **Master Equaliser**: lo cut, three shelf/bell bands and hi cut.
- **Surround** from quad and 5.1 up to 9.1.6, with a decorrelated reverb for each speaker pair.
- Preset files, a dark and a light theme, program automation, and Large Blocks, Low CPU and Half Rate modes.

## Download and install

Get the installer for your system from the [Releases](https://github.com/chmaha/numinous960/releases) page.

| System | Installer | Plugins go to |
|---|---|---|
| Linux | `Numinous960-<version>-linux-x86_64.tar.gz`: unpack it and run `./install.sh` in the folder (add `--system` with sudo for all users, `--uninstall` to remove) | `~/.vst3`, `~/.clap` |
| macOS | `Numinous960-<version>-macos.pkg` (universal, Apple silicon and Intel) | `/Library/Audio/Plug-Ins/VST3`, `CLAP`, `Components` |
| Windows | `Numinous960-<version>-windows-x64.exe` | `C:\Program Files\Common Files\VST3`, `CLAP` |

The macOS and Windows installers are not signed by Apple or Microsoft, so the system warns the first time:

- **macOS:** if the installer is blocked, open *System Settings → Privacy & Security* and click **Open Anyway** next to the message about Numinous960, or clear the download flag in Terminal first: `xattr -d com.apple.quarantine ~/Downloads/Numinous960-*-macos.pkg`.
- **Windows:** "Windows protected your PC" → **More info** → **Run anyway**.

## Building

    git clone --recursive https://github.com/chmaha/numinous960
    cd numinous960
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build --target Numinous960_VST3 Numinous960_CLAP

The installers put `resources/vapor/Vapor960.irdata` in the Numinous960 data folder (`~/.local/share/Numinous960` on Linux); copy it there after building, or drop it on the plugin window. [NOTES.md](NOTES.md) covers the layout and the checks. Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## Vapor960 IR pack (optional)

**Vapor960 IR Pack** in the gear menu writes all 115 presets to one file (about 520 MB), so they load faster. You can stop and carry on later. A pack made with the [`vapor` program](https://github.com/chmaha/vapor/releases) (`vapor --set Vapor960 --format pack --all`) works too: drop it on the window.

The IR pack is worth having if:

- you browse a lot of presets and want each one to play sooner
- your computer is slow, or busy when you change presets
- your projects use many instances, so they open sooner

If you mostly pick one preset and stay with it, you can leave it out. The sound is the same either way.

## Credits and licence

Numinous960 is by chmaha and builds on Sublime7 and Fabled480 by chmaha. It is free software under the GNU General Public License, version 3 or later ([LICENSE](LICENSE)).

The convolution engine, decay rebuilding, roll-offs and delay are based on [Concert7](https://github.com/pschopen/concert7) by pschopen. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the rest.

Numinous960 and Vapor960 are not affiliated with or endorsed by Lexicon or Harman.

Claude generated some of this code.
