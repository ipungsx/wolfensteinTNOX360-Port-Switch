#!/usr/bin/env bash
# zlib and expat for Mesa's Horizon build, into $DEVKITPRO/portlibs/switch (when devkitPro's switch-zlib and
# switch-expat packages are not installed), with a pkg-config wrapper.
set -euo pipefail
DKP=${DEVKITPRO:-/opt/devkitpro}
P=$DKP/portlibs/switch
mkdir -p "$P/include" "$P/lib/pkgconfig" "$P/bin"
if [ ! -x "$P/bin/aarch64-none-elf-pkg-config" ]; then
  cat > "$P/bin/aarch64-none-elf-pkg-config" <<EOW
#!/bin/sh
export PKG_CONFIG_DIR=
export PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_LIBDIR=$P/lib/pkgconfig
exec pkg-config --static "\$@"
EOW
  chmod +x "$P/bin/aarch64-none-elf-pkg-config"
fi
export PATH=$DKP/devkitA64/bin:$PATH
CF="-D__SWITCH__ -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIC -ftls-model=local-exec -ffunction-sections -fdata-sections -O2 -isystem $DKP/libnx/include"
W=$(mktemp -d)
if [ ! -f "$P/lib/libz.a" ]; then
  git clone -q --depth 1 --branch v1.3.1 https://github.com/madler/zlib "$W/zlib"
  (cd "$W/zlib" && CC=aarch64-none-elf-gcc AR=aarch64-none-elf-ar RANLIB=aarch64-none-elf-ranlib CFLAGS="$CF" \
     ./configure --static --prefix="$P" && make -j2 libz.a && make install)
fi
if [ ! -f "$P/lib/libexpat.a" ]; then
  git clone -q --depth 1 --branch R_2_6_4 https://github.com/libexpat/libexpat "$W/expat"
  cmake -S "$W/expat/expat" -B "$W/expat/b" -G Ninja -DCMAKE_SYSTEM_NAME=Generic -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_C_COMPILER=aarch64-none-elf-gcc -DCMAKE_C_FLAGS="$CF -DXML_POOR_ENTROPY" \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_INSTALL_PREFIX="$P" -DEXPAT_BUILD_TOOLS=OFF \
    -DEXPAT_BUILD_EXAMPLES=OFF -DEXPAT_BUILD_TESTS=OFF -DEXPAT_BUILD_DOCS=OFF -DEXPAT_SHARED_LIBS=OFF \
    -DEXPAT_BUILD_PKGCONFIG=ON -DEXPAT_WITH_GETRANDOM=OFF -DEXPAT_WITH_SYS_GETRANDOM=OFF \
    -DEXPAT_WITH_ARC4RANDOM=OFF -DEXPAT_WITH_ARC4RANDOM_BUF=OFF -DHAVE_ARC4RANDOM_BUF=0 -DHAVE_ARC4RANDOM=0
  ninja -C "$W/expat/b" install
fi
if [ ! -f "$P/lib/libzstd.a" ]; then
  git clone -q --depth 1 --branch v1.5.6 https://github.com/facebook/zstd "$W/zstd"
  make -C "$W/zstd/lib" -j2 libzstd.a CC=aarch64-none-elf-gcc AR=aarch64-none-elf-ar CFLAGS="$CF" \
    ZSTD_LEGACY_SUPPORT=0
  cp "$W/zstd/lib/libzstd.a" "$P/lib/"
  cp "$W/zstd/lib/zstd.h" "$W/zstd/lib/zdict.h" "$W/zstd/lib/zstd_errors.h" "$P/include/"
  printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: zstd\nDescription: zstd\nVersion: 1.5.6\nLibs: -L${libdir} -lzstd\nCflags: -I${includedir}\n' "$P" > "$P/lib/pkgconfig/libzstd.pc"
fi
# Rust std links -ldl -lrt -lutil: empty archives (Mesa's rust_switch_stubs.c has the symbols it needs).
echo "void __mesa_switch_stub_lib(void) {}" > "$W/stub.c"
aarch64-none-elf-gcc -c "$W/stub.c" -o "$W/stub.o"
for L in dl rt util; do [ -f "$P/lib/lib$L.a" ] || aarch64-none-elf-ar rcs "$P/lib/lib$L.a" "$W/stub.o"; done
rm -rf "$W"
