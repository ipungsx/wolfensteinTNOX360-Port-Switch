#!/usr/bin/env bash
# wtno-nx: the whole Vulkan build on Linux (Ubuntu 24.04), without Docker. Run from the repository root.
#
#   bash wtno/tools/build_switch.sh            # driver (once), SDK (once), then the NRO
#
# Needs: devkitA64 + libnx in /opt/devkitpro, cmake, ninja, python3, git, a Rust toolchain whose sysroot has the
# aarch64-unknown-linux-gnu std (rustup target add aarch64-unknown-linux-gnu, or tools/rust_std_aarch64.sh), bindgen,
# cbindgen, LLVM 15 (llvm-15-dev libllvmspirvlib-15-dev libclc-15-dev libclang-15-dev), meson >= 1.4, mako.
# The recompiled code of YOUR default.xex must be in wtno/recomp/generated/default (tools/codegen.sh).
set -euo pipefail
ROOT=$(pwd)
JOBS=${JOBS:-$(nproc)}
DKP=${DEVKITPRO:-/opt/devkitpro}

# --- 0. Rust std for aarch64-unknown-linux-gnu (NAK), when the toolchain lacks it
if [ ! -d "$(rustc --print sysroot)/lib/rustlib/aarch64-unknown-linux-gnu/lib" ]; then
  rustup target add aarch64-unknown-linux-gnu 2>/dev/null || bash "$ROOT/wtno/tools/rust_std_aarch64.sh"
fi

# --- 1. Mesa/NVK for Horizon (danfromtico/mesa-switch, pinned as F.E.A.R. NX), staged in sdk/nvk/lib
MESA=$ROOT/third_party/mesa-switch
MESA_COMMIT=d4a00ea0ab3f59afb967cc5d779e4263d237bd77
if [ ! -f "$ROOT/sdk/nvk/lib/libvulkan.a" ]; then
  if [ ! -d "$MESA/.git" ]; then
    git init -q "$MESA"
    git -C "$MESA" remote add origin https://github.com/danfromtico/mesa-switch
    git -C "$MESA" fetch -q --depth=1 --no-tags origin $MESA_COMMIT
    git -C "$MESA" checkout -q --detach FETCH_HEAD
    for p in "$ROOT"/patches/mesa-switch/000*.patch; do git -C "$MESA" apply "$p"; done
  fi
  P=$DKP/portlibs/switch
  mkdir -p /usr/local/libexec "$P/include" "$P/lib/pkgconfig" "$P/bin"
  cp "$MESA/bindgen-switch-wrapper.sh" /usr/local/libexec/bindgen
  cp "$MESA/rustc-switch-wrapper.sh" /usr/local/libexec/rustc
  cp "$MESA/bindgen-atomic-shim.h" /usr/local/libexec/
  chmod +x /usr/local/libexec/bindgen /usr/local/libexec/rustc
  cp "$MESA/src/gallium/winsys/nouveau/drm/nouveau.h" "$MESA/src/nouveau/headers/nv_device_info.h" "$P/include/"
  bash "$ROOT/wtno/tools/switch_portlibs.sh"
  [ -d /usr/lib/llvm-15/lib/clang/15 ] || ln -sf /usr/lib/llvm-15/lib/clang/15.0.7 /usr/lib/llvm-15/lib/clang/15
  printf "[binaries]\nllvm-config = '/usr/bin/llvm-config-15'\n" > "$MESA/llvm15-native.txt"
  (cd "$MESA" && meson setup builddir-native --wipe --native-file llvm15-native.txt -Dvulkan-drivers= \
     -Dgallium-drivers= -Dshader-cache=true -Dplatforms= -Dglx=disabled -Degl=disabled -Dopengl=false \
     -Dgles1=disabled -Dgles2=disabled -Dtools=[] -Dllvm=enabled -Dmesa-clc=enabled -Dprecomp-compiler=enabled \
     -Dinstall-mesa-clc=true)
  ninja -j"$JOBS" -C "$MESA/builddir-native" src/compiler/clc/mesa_clc src/compiler/spirv/vtn_bindgen2
  export MESA_SWITCH_RUST_TARGET=aarch64-unknown-linux-gnu
  export PATH=/usr/local/libexec:$MESA/builddir-native/src/compiler/clc:$MESA/builddir-native/src/compiler/spirv:$PATH
  (cd "$MESA" && meson setup builddir-switch --wipe --cross-file switch_cross_file.txt --native-file p8-native.txt \
     --buildtype=release -Doptimization=1 -Db_lto=false -Db_ndebug=true -Dvulkan-drivers=nouveau \
     -Dgallium-drivers=nouveau -Dshader-cache=true -Dgallium-rusticl=false -Dplatforms=switch -Dglx=disabled \
     -Degl=disabled -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dllvm=disabled -Dshared-glapi=disabled \
     -Dshared-llvm=disabled -Dmesa-clc=system -Dprecomp-compiler=system -Dcpp_rtti=false)
  ninja -j"$JOBS" -C "$MESA/builddir-switch" src/nouveau/vulkan/libvulkan.a src/nouveau/compiler/libnak_rs.a
  mkdir -p "$ROOT/sdk/nvk/lib"
  python3 "$ROOT/wtno/tools/stage-mesa-archive.py" "$MESA/builddir-switch/src/nouveau/vulkan/libvulkan.a" \
    "$ROOT/sdk/nvk/lib/libvulkan.a" --ranlib "$DKP/devkitA64/bin/aarch64-none-elf-ranlib"
  cp "$MESA/builddir-switch/src/nouveau/compiler/libnak_rs.a" "$ROOT/sdk/nvk/lib/"
fi

# --- 2. ReXGlue 0.10.0 as F.E.A.R. NX pins it (native-vulkan snapshot + overlays), then this project's patches
SDK=$ROOT/third_party/rexglue-sdk
if [ ! -f "$SDK/.wtno-patched" ]; then
  if [ ! -d "$SDK/.git" ]; then
    git clone -q --no-checkout https://github.com/rexglue/rexglue-sdk.git "$SDK"
  fi
  git -C "$SDK" checkout -q --detach c94f5ebdcb3c9d1a460ca48e04f9758448f8d518
  git -C "$SDK" apply --index "$ROOT/patches/native-vulkan/rexglue-sdk.patch"
  git -C "$SDK" submodule update --init --recursive
  git -C "$SDK" apply --index "$ROOT/patches/native-vulkan/gamma-present.patch"
  git -C "$SDK" apply "$ROOT/patches/native-vulkan/input-release.patch"
  for p in "$ROOT"/wtno/sdk-patches/*.patch; do git -C "$SDK" apply "$p"; done  # 0002 matters on desktop only
  touch "$SDK/.wtno-patched"
fi

# --- 3. The NRO
cmake -S wtno -B wtno/out/sw -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/wtno/tools/switch/toolchain.cmake" -DREXSDK_DIR="$SDK" \
  -DREXGLUE_SWITCH_NVK_SDK="$ROOT/sdk/nvk" -DWTNO_GENERATED_DIR="$ROOT/wtno/recomp/generated/default"
cmake --build wtno/out/sw --target wtno -- -j"$JOBS"
ls -l wtno/out/sw/wtno.nro
