#!/bin/sh
# Numinous960 installer for macOS
# Copyright (C) 2026 chmaha, GPL-3.0-or-later

here=$(cd "$(dirname "$0")" && pwd)
plugins="$HOME/Library/Audio/Plug-Ins"
data="$HOME/Library/Application Support/Numinous960"

echo "Numinous960 @VERSION@"
echo "Installing VST3, CLAP and Audio Unit into $plugins"
echo "and the Vapor960 presets and the manual into $data"
echo

set -e
mkdir -p "$plugins/VST3" "$plugins/CLAP" "$plugins/Components" "$data"
for p in "VST3/Numinous960.vst3" "CLAP/Numinous960.clap" "Components/Numinous960.component"; do
    rm -rf "$plugins/$p"
    cp -R "$here/$(basename "$p")" "$plugins/$p"
    xattr -dr com.apple.quarantine "$plugins/$p" 2>/dev/null || true
done
for f in LICENSE.txt THIRD_PARTY_NOTICES.md "Numinous960 Manual.pdf" Vapor960.irdata; do
    if [ -f "$here/$f" ]; then cp "$here/$f" "$data/"; fi
done
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo "Done. Rescan plug-ins in your host."
echo "To remove Numinous960, delete the three Numinous960 plug-ins above and the folder $data"
