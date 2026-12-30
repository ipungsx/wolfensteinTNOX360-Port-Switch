#!/bin/bash
# Build wtno.nro with devkitPro's toolchain (Linux; macOS works the same way with Homebrew's tools).
#
# Once:
#   1. devkitPro (https://devkitpro.org/wiki/Getting_Started):  sudo dkp-pacman -S switch-dev deko3d
#      (or tools/../toolchain/build_devkita64.sh, which builds the same toolchain from its GitHub sources)
#   2. cmake, ninja, python3, git, clang >= 19 (for the host codegen tool)
#   3. wtno/tools/codegen.sh path/to/game/default.xex     (the recompiled code, from your disc)
#
# Then, from the repository root:   wtno/tools/build_linux.sh
# The NRO ends up in wtno/out/sw/wtno.nro (copy it as sdmc:/switch/wtno-nx/wtno-nx.nro).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GEN="${WTNO_GEN_DIR:-$ROOT/wtno/recomp/generated/default}"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export PATH="$DEVKITPRO/tools/bin:$PATH"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN)}"

[ -x "$DEVKITPRO/devkitA64/bin/aarch64-none-elf-g++" ] || { echo "devkitA64 not found in $DEVKITPRO (step 1)"; exit 1; }
[ -f "$DEVKITPRO/libnx/lib/libdeko3d.a" ] || { echo "deko3d not installed in $DEVKITPRO/libnx (step 1)"; exit 1; }
[ -f "$GEN/sources.cmake" ] || { echo "no recompiled code in $GEN: run wtno/tools/codegen.sh (step 3)"; exit 1; }

cd "$ROOT"
if [ ! -f sdk/CMakeLists.txt ]; then
  echo "== sdk submodule"
  git submodule update --init sdk
fi
if [ ! -f sdk/thirdparty/uam/uam_api.h ]; then
  echo "== Switch third-party sources"
  (cd sdk && python3 tools/switch_setup.py)
fi

# ds2-nx's SDK patches (wtno/sdk-patches/), applied once, in order (see ds2-nx's PORTING.md for each).
PATCH_STAMP=wtno/out/sdk-patches.stamp
PATCHES=("$ROOT"/wtno/sdk-patches/*.patch)
PATCH_HASH="$(cat "${PATCHES[@]}" | sha256sum | cut -d' ' -f1)"
# Only advance known 0057..0059 installs. Validate the stamp and each
# affected SDK file before applying any part of an upgrade.
UPGRADE=()
can_upgrade_sdk() {
  local last=$((${#PATCHES[@]} - 1)) start old
  [[ -f "$PATCH_STAMP" && ${PATCHES[last]} == */0060-deko3d-draw-data.patch &&
     ${PATCHES[last-1]} == */0059-xma-single-packet.patch &&
     ${PATCHES[last-2]} == */0058-deko3d-neon-vt-mips.patch ]] || return 1
  old=$(cat "$PATCH_STAMP")
  for ((start=last; start>=last-2; --start)); do
    if [[ $old == "$(cat "${PATCHES[@]:0:start}" | sha256sum | cut -d' ' -f1)" ]]; then
      break
    fi
  done
  (( start >= last-2 )) || return 1
  if (( start == last-2 )); then
    [[ $(sha256sum sdk/src/x360/deko/texturas.cpp | cut -d' ' -f1) == b62f9bcb53f865c9e7ef48c7a61cf539e780510a5fcf04dcb5d1b03a0d6012a8 ]] || return 1
  fi
  if (( start <= last-1 )); then
    [[ $(sha256sum sdk/src/audio/xma_context.cpp | cut -d' ' -f1) == 845665d00d8ae99e930c27c510645e15c130816775936173c4f9ea397dd4eebe ]] || return 1
  fi
  [[ $(sha256sum sdk/src/x360/deko/dibujos.cpp | cut -d' ' -f1) == 59d3bd21446d78cb195b783580633255c7ec051519ae29e90097cd6b68fea502 ]] || return 1
  UPGRADE=("${PATCHES[@]:start}")
  git -C sdk apply --check "${UPGRADE[@]}"
}
if [ -f "$PATCH_STAMP" ] && [ "$(cat "$PATCH_STAMP")" = "$PATCH_HASH" ]; then
  echo "== sdk patches already applied"
elif can_upgrade_sdk; then
  echo "== updating SDK through patch 0060"
  git -C sdk apply "${UPGRADE[@]}"
  echo "$PATCH_HASH" > "$PATCH_STAMP"
  RECONFIGURE=1
elif git -C sdk diff --quiet --ignore-submodules -- . ':!thirdparty'; then
  for p in "${PATCHES[@]}"; do
    echo "== sdk patch: $(basename "$p")"
    git -C sdk apply "$p"
  done
  mkdir -p wtno/out && echo "$PATCH_HASH" > "$PATCH_STAMP"
else
  echo "sdk/ has local changes or a different patch series. Preserve your work and build in a clean checkout."
  exit 1
fi

BUILD=wtno/out/sw
if [ ! -f "$BUILD/build.ninja" ] || [ "${RECONFIGURE:-0}" = 1 ]; then
  echo "== configure"
  cmake -S wtno -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$ROOT/tools/switch/cmake/switch-devkitA64.cmake" \
    -DREXSDK_DIR="$ROOT/sdk" -DWTNO_GEN_DIR="$GEN" -DREXGLUE_SWITCH_DEKO3D=ON
fi

echo "== build ($JOBS jobs)"
cmake --build "$BUILD" -j "$JOBS"
ls -la "$BUILD/wtno.nro"
