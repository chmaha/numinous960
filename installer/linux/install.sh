#!/bin/sh
# Numinous960 installer for Linux
# Copyright (C) 2026 chmaha, GPL-3.0-or-later

set -e

version="@VERSION@"
mode=user
action=install

usage()
{
    cat <<EOF
Numinous960 $version installer

Run it from the unpacked folder.

  sh $0              install for this user (~/.vst3, ~/.clap, ~/.local/share/Numinous960)
  sh $0 --system     install for all users (/usr/lib/vst3, /usr/lib/clap, /usr/share/Numinous960), run with sudo
  sh $0 --uninstall  remove a user install (add --system to remove a system install)
  sh $0 --help       show this text
EOF
}

for arg in "$@"; do
    case "$arg" in
        --system) mode=system ;;
        --user) mode=user ;;
        --uninstall) action=uninstall ;;
        -h|--help) usage; exit 0 ;;
        *) echo "unknown option: $arg"; usage; exit 1 ;;
    esac
done

if [ "$mode" = system ]; then
    vst3_dir=/usr/lib/vst3
    clap_dir=/usr/lib/clap
    data_dir="/usr/share/Numinous960"
    if [ "$(id -u)" -ne 0 ]; then
        echo "A system install needs root: sudo sh $0 $*"
        exit 1
    fi
else
    vst3_dir="$HOME/.vst3"
    clap_dir="$HOME/.clap"
    data_dir="${XDG_DATA_HOME:-$HOME/.local/share}/Numinous960"
fi

if [ "$action" = uninstall ]; then
    rm -rf "$vst3_dir/Numinous960.vst3" "$clap_dir/Numinous960.clap" \
           "$data_dir/LICENSE.txt" "$data_dir/THIRD_PARTY_NOTICES.md" \
           "$data_dir/Numinous960 Manual.pdf" "$data_dir/Vapor960.irdata"
    rmdir "$data_dir" 2>/dev/null || true
    echo "Numinous960 removed from $vst3_dir, $clap_dir and $data_dir"
    exit 0
fi

here=$(cd "$(dirname "$0")" && pwd)
if [ ! -f "$here/Numinous960.clap" ] || [ ! -d "$here/Numinous960.vst3" ]; then
    echo "Run install.sh from the unpacked Numinous960 folder"
    exit 1
fi

mkdir -p "$vst3_dir" "$clap_dir" "$data_dir"
rm -rf "$vst3_dir/Numinous960.vst3"
cp -R "$here/Numinous960.vst3" "$vst3_dir/"
cp "$here/Numinous960.clap" "$clap_dir/"
for f in LICENSE.txt THIRD_PARTY_NOTICES.md "Numinous960 Manual.pdf" Vapor960.irdata; do
    if [ -f "$here/$f" ]; then cp "$here/$f" "$data_dir/"; fi
done

echo "Numinous960 $version installed:"
echo "  VST3    $vst3_dir/Numinous960.vst3"
echo "  CLAP    $clap_dir/Numinous960.clap"
echo "  manual  $data_dir/Numinous960 Manual.pdf"
echo
echo "Open Numinous960 in your host. The 115 Vapor960 presets are ready to play."
