#!/bin/sh
# Numinous960 installers built locally on Linux. Releases come from .github/workflows/release.yml;
# this is the offline fallback (macOS as a zip with an install script, since pkgbuild needs a Mac)
# Copyright (C) 2026 chmaha, GPL-3.0-or-later
#
# Expects these build folders (see NOTES.md, Installers):
#   build/linux       native release build
#   build/win64       clang-cl + xwin cross build
#   build/mac-arm64   osxcross arm64 build
#   build/mac-x86_64  osxcross x86_64 build
# Writes build/installer/Numinous960-<version>-{linux-x86_64.tar.gz,windows-x64.exe,macos.zip}

set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
version=${VERSION:-$(sed -n 's/^project(NUMINOUS960 VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")}
out="$root/build/installer"
rel=Numinous960_artefacts/Release
manual="$root/docs/Numinous960-Manual.pdf"
lipo=${LIPO:-$HOME/osxcross/target/bin/aarch64-apple-darwin23.5-lipo}
rcodesign=${RCODESIGN:-$HOME/.local/bin/rcodesign}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

mkdir -p "$out"

common()
{
    cp "$root/LICENSE" "$1/LICENSE.txt"
    cp "$root/THIRD_PARTY_NOTICES.md" "$1/"
    if [ -f "$manual" ]; then cp "$manual" "$1/Numinous960 Manual.pdf"; fi
    cp "$root/resources/vapor/Vapor960.irdata" "$1/"
    mkdir -p "$1/licenses/fonts" "$1/licenses/JUCE" "$1/licenses/clap-juce-extensions" "$1/licenses/clap"
    for f in doto fira leaguespartan; do cp "$root/resources/fonts/$f/OFL.txt" "$1/licenses/fonts/$f-OFL.txt"; done
    cp "$root/resources/fonts/liberation/LICENSE" "$1/licenses/fonts/liberation-LICENSE.txt"
    cp "$root/libs/JUCE/LICENSE.md" "$1/licenses/JUCE/"
    cp "$root/libs/clap-juce-extensions/LICENSE.md" "$1/licenses/clap-juce-extensions/"
    cp "$root/libs/clap-juce-extensions/clap-libs/clap/LICENSE" "$1/licenses/clap/LICENSE.txt"
}

# Linux
if [ -d "$root/build/linux/$rel" ]; then
    sh "$root/installer/package.sh" linux "$root/build/linux/$rel" "$out"
fi

# Windows
if [ -d "$root/build/win64/$rel" ]; then
    sh "$root/installer/package.sh" windows "$root/build/win64/$rel" "$out"
fi

# macOS
if [ -d "$root/build/mac-arm64/$rel" ] && [ -d "$root/build/mac-x86_64/$rel" ]; then
    s="$work/macos/Numinous960-$version"
    mkdir -p "$s"
    for b in "VST3/Numinous960.vst3" "AU/Numinous960.component" "CLAP/Numinous960.clap"; do
        name=$(basename "$b")
        cp -R "$root/build/mac-arm64/$rel/$b" "$s/$name"
        rm -rf "$s/$name/Contents/_CodeSignature"
        "$lipo" -create "$root/build/mac-arm64/$rel/$b/Contents/MacOS/Numinous960" "$root/build/mac-x86_64/$rel/$b/Contents/MacOS/Numinous960" \
            -output "$s/$name/Contents/MacOS/Numinous960"
        "$rcodesign" sign "$s/$name" >/dev/null
    done
    common "$s"
    sed "s/@VERSION@/$version/" "$root/installer/macos/Install Numinous960.command" > "$s/Install Numinous960.command"
    chmod +x "$s/Install Numinous960.command"
    t="$out/Numinous960-$version-macos.zip"
    rm -f "$t"
    (cd "$work/macos" && zip -q -r -y "$t" "Numinous960-$version")
    echo "$t"
fi
