#!/bin/bash
# Build wtno.nro with the Mesa NVK Vulkan renderer (https://github.com/danfromtico/mesa-switch).
#
# Needs:
#   1. devkitPro devkitA64 + switch-dev + switch-expat + switch-zstd + switch-zlib
#   2. Mesa Switch Horizon SDK extracted (pass REXGLUE_SWITCH_NVK_SDK=.../opt/devkitpro/portlibs/switch)
#   3. wtno/tools/codegen.sh path/to/game/default.xex
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GEN="${WTNO_GEN_DIR:-$ROOT/wtno/recomp/generated/default}"
NVK_SDK="${REXGLUE_SWITCH_NVK_SDK:-$ROOT/wtno/out/mesa-sdk/opt/devkitpro/portlibs/switch}"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export PATH="$DEVKITPRO/tools/bin:$PATH"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN)}"

[ -x "$DEVKITPRO/devkitA64/bin/aarch64-none-elf-g++" ] || { echo "devkitA64 not found in $DEVKITPRO"; exit 1; }
[ -f "$NVK_SDK/lib/libvulkan.a" ] || { echo "libvulkan.a not found in $NVK_SDK (set REXGLUE_SWITCH_NVK_SDK)"; exit 1; }
[ -f "$GEN/sources.cmake" ] || { echo "no recompiled code in $GEN: run wtno/tools/codegen.sh"; exit 1; }

cd "$ROOT"
BUILD=wtno/out/sw-vulkan
if [ ! -f "$BUILD/build.ninja" ] || [ "${RECONFIGURE:-0}" = 1 ]; then
  cmake -S wtno -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$ROOT/tools/switch/cmake/switch-devkitA64.cmake" \
    -DREXSDK_DIR="$ROOT/sdk" -DWTNO_GEN_DIR="$GEN" \
    -DREXGLUE_SWITCH_DEKO3D=OFF -DREXGLUE_USE_VULKAN=ON \
    -DREXGLUE_SWITCH_NVK_SDK="$NVK_SDK"
fi

cmake --build "$BUILD" -j "$JOBS"
ls -la "$BUILD/wtno.nro"
