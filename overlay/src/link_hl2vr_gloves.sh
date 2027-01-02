#!/usr/bin/env bash
# Give the mounted VR glove model its own name. Never replace HL2's player.mdl.
set -eu
vr=$(realpath -e -- "${1:?Pass the installed Half-Life 2 VR/hlvr directory}")
mod=$(realpath -e -- "${2:?Pass the hl2coop_vr mod directory}")
test -f "$mod/gameinfo.txt"
dest="$mod/models/hl2vr_hev"
files=(player.mdl player.vvd player.dx90.vtx player.dx80.vtx player.sw.vtx)
for name in "${files[@]}"; do
    test -r "$vr/models/$name" || { echo "Missing $vr/models/$name" >&2; exit 1; }
    if [[ -e "$dest/$name" && ! -L "$dest/$name" ]]; then
        echo "Existing file at $dest/$name" >&2
        exit 1
    fi
done
mkdir -p "$dest"
for name in "${files[@]}"; do
    ln -sfnT -- "$vr/models/$name" "$dest/$name"
done
