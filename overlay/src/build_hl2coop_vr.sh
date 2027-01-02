#!/bin/bash
set -euo pipefail

script=$(readlink -f -- "$0")
pushd "$(dirname -- "$script")" > /dev/null

# Run inside Valve's Steam Runtime Sniper SDK container when invoked on host
if [[ ! -f /run/.containerenv ]]; then
    if ! command -v podman &> /dev/null; then
        echo "Error: podman is not installed."
        exit 1
    fi

    mod_src_dir=$(pwd)
    mod_src_dir_name=$(basename -- "$mod_src_dir")
    mod_base_dir=$(dirname -- "$mod_src_dir")
    ccache_dir="${CCACHE_DIR:-$HOME/.ccache}"
    mkdir -p "$ccache_dir"

    tty_flags=()
    if [[ -t 0 && -t 1 ]]; then
        tty_flags=(-it)
    fi

    image="registry.gitlab.steamos.cloud/steamrt/sniper/sdk:latest"
    echo "Running build inside $image"
    podman run \
        --env "CCACHE_DIR=$ccache_dir" \
        --userns=keep-id \
        --rm "${tty_flags[@]}" \
        --mount "type=bind,source=$ccache_dir,target=$ccache_dir" \
        --mount "type=bind,source=$mod_base_dir,target=/my_mod" \
        "$image" \
        "/my_mod/$mod_src_dir_name/$(basename -- "$script")" \
        "$@"

    sourcemod_dir="$HOME/.local/share/Steam/steamapps/sourcemods/hl2coop_vr"
    if [[ -d "$sourcemod_dir" ]]; then
        cp -f "$mod_base_dir/game/mod_hl2mp/gameinfo.txt" "$sourcemod_dir/"
        mkdir -p "$sourcemod_dir/bin/linux64"
        cp -u "$mod_base_dir/game/mod_hl2mp/bin/linux64/client.so" "$sourcemod_dir/bin/linux64/"
        cp -u "$mod_base_dir/game/mod_hl2mp/bin/linux64/server.so" "$sourcemod_dir/bin/linux64/"
        if [[ -d "$mod_base_dir/game/mod_hl2mp/vr_actions" ]]; then
            mkdir -p "$sourcemod_dir/vr_actions"
            cp -f "$mod_base_dir/game/mod_hl2mp/vr_actions/"*.json "$sourcemod_dir/vr_actions/"
        fi
        if [[ -d "$mod_base_dir/game/mod_hl2mp/resource" ]]; then
            mkdir -p "$sourcemod_dir/resource"
            cp -f "$mod_base_dir/game/mod_hl2mp/resource/"*.res "$sourcemod_dir/resource/"
        fi
        if [[ -d "$mod_base_dir/game/mod_hl2mp/materials/sprites" ]]; then
            mkdir -p "$sourcemod_dir/materials/sprites"
            cp -f "$mod_base_dir/game/mod_hl2mp/materials/sprites/"*.vmt "$sourcemod_dir/materials/sprites/"
        fi
        if [[ -f "$mod_base_dir/game/mod_hl2mp/cfg/skill.cfg" ]]; then
            mkdir -p "$sourcemod_dir/cfg"
            cp -f "$mod_base_dir/game/mod_hl2mp/cfg/skill.cfg" "$sourcemod_dir/cfg/skill.cfg"
        fi
        echo "Synced binaries, gameinfo.txt, cfg/skill.cfg, resource/*.res, materials/sprites, and vr_actions to $sourcemod_dir"
    fi
    exit 0
fi

BUILD_MODE="${1:-release}"
if [[ "$BUILD_MODE" != "debug" && "$BUILD_MODE" != "release" ]]; then
    echo "Usage: $0 [debug|release]"
    exit 1
fi

solution_out="_vpc_/sdk_hl2coop_vr"
build_dir="${solution_out}_$BUILD_MODE"

if [[ ! -e "$build_dir/build.ninja" || game/server/server_hl2mp.vpc -nt "$build_dir/build.ninja" || game/client/client_hl2mp.vpc -nt "$build_dir/build.ninja" ]]; then
    devtools/bin/vpc /hl2mp /linux64 /ninja /define:SOURCESDK +everything /nosrcctl /mksln "$solution_out"
fi

sed -i 's/-fpredictive-commoning//g; s/-fvar-tracking-assignments//g' "$build_dir/compile_commands.json"

ninja -C "$build_dir" -j"$(nproc)"

popd > /dev/null
