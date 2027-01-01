#!/usr/bin/env bash
set -euo pipefail

SDK_COMMIT="93cc9fd08e7fcf31c91429bedf205f4d369eadea"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
TARGET_DIR="${1:-$SCRIPT_DIR/source-sdk-2013}"

if [[ ! -d "$TARGET_DIR/.git" ]]; then
    echo "Cloning ValveSoftware/source-sdk-2013 into $TARGET_DIR..."
    git clone https://github.com/ValveSoftware/source-sdk-2013.git "$TARGET_DIR"
fi

pushd "$TARGET_DIR" > /dev/null
git fetch origin "$SDK_COMMIT" --depth 1 || true
git checkout "$SDK_COMMIT"
git apply --check "$SCRIPT_DIR/hl2coop-vr.patch"
git apply "$SCRIPT_DIR/hl2coop-vr.patch"
cp -a "$SCRIPT_DIR/overlay/." "$TARGET_DIR/"
chmod +x "$TARGET_DIR/src/build_hl2coop_vr.sh"
popd > /dev/null

echo "Applied HL2 Co-op VR patch and overlay to $TARGET_DIR"
echo "Next: download libopenvr_api.so into $TARGET_DIR/game/mod_hl2mp/bin/linux64/ (for VR) and run:"
echo "  $TARGET_DIR/src/build_hl2coop_vr.sh release"
