#!/usr/bin/env bash
# Builds devkitA64 (devkitPro binutils 2.45.1, gcc 16.1.0 with devkitPro's patch, devkitPro newlib) from GitHub
# sources, following devkitPro/buildscripts, into /opt/devkitpro. Used when pkg.devkitpro.org is unreachable.
# Then run toolchain/build_libnx.sh for libnx, deko3d and the switch tools.
# Host packages (Debian/Ubuntu): build-essential libgmp-dev libmpfr-dev libmpc-dev flex bison texinfo autoconf
# automake libtool meson pkg-config zlib1g-dev
set -euo pipefail
J=${J:-2}
SRC=$HOME/tc/src; BLD=$HOME/tc/build; BS=$HOME/ref/buildscripts
export DEVKITPRO=/opt/devkitpro
prefix=$DEVKITPRO/devkitA64; target=aarch64-none-elf
export PATH=$prefix/bin:$PATH
mkdir -p $BLD $SRC; mkdir -p $DEVKITPRO 2>/dev/null || sudo mkdir -p $DEVKITPRO
[ -w $DEVKITPRO ] || sudo chown -R $(id -u):$(id -g) $DEVKITPRO

# sources (shallow clones from GitHub)
fetch() { [ -d "$SRC/$1" ] || git clone -q --depth 1 -b "$3" "$2" "$SRC/$1"; }
fetch binutils https://github.com/devkitPro/binutils-gdb devkitA64-binutils-2.45.1
fetch gcc https://github.com/gcc-mirror/gcc releases/gcc-16.1.0
fetch newlib https://github.com/devkitPro/newlib devkitPro
[ -d $BS ] || git clone -q --depth 1 https://github.com/devkitPro/buildscripts $BS
for r in libnx switch-tools; do [ -d $SRC/$r ] || git clone -q --depth 1 https://github.com/switchbrew/$r $SRC/$r; done
for r in deko3d general-tools devkita64-rules dekotools; do
  [ -d $SRC/$r ] || git clone -q --depth 1 https://github.com/devkitPro/$r $SRC/$r
done

step() { echo "=== $(date +%T) $*"; }

# patches
if [ ! -f $BLD/patched ]; then
  # binutils: devkitPro's branch already carries its patch
  (cd $SRC/gcc && patch -p1 -N < $BS/patches/gcc-16.1.0-1.patch) || true
  touch $BLD/patched
fi

if [ ! -f $BLD/done-binutils ]; then
  step binutils
  mkdir -p $BLD/binutils && cd $BLD/binutils
  $SRC/binutils/configure --prefix=$prefix --target=$target --disable-nls --disable-werror \
    --enable-lto --enable-plugins --enable-poison-system-directories \
    --disable-gdb --disable-gdbserver --disable-sim --disable-gprofng --disable-libdecnumber --disable-readline
  make -j$J; make install; touch $BLD/done-binutils
fi

if [ ! -f $BLD/done-gcc1 ]; then
  step gcc stage1
  mkdir -p $BLD/gcc && cd $BLD/gcc
  CFLAGS_FOR_TARGET="-O2 -ffunction-sections -fdata-sections" CXXFLAGS_FOR_TARGET="-O2 -ffunction-sections -fdata-sections" $SRC/gcc/configure --target=$target --prefix=$prefix \
    --enable-languages=c,c++,lto --with-gnu-as --with-gnu-ld --with-gcc \
    --enable-cxx-flags='-ffunction-sections' --disable-libstdcxx-verbose \
    --enable-poison-system-directories --enable-threads=posix --disable-win32-registry \
    --disable-nls --disable-debug --disable-libmudflap --disable-libssp --disable-libgomp \
    --disable-libstdcxx-pch --enable-libstdcxx-time=yes --enable-libstdcxx-filesystem-ts \
    --with-newlib=yes --with-native-system-header-dir=/include --with-sysroot=$prefix/$target \
    --enable-lto --disable-tm-clone-registry --disable-__cxa_atexit --disable-bootstrap \
    --with-march=armv8 --enable-multilib --with-pkgversion="devkitA64-src"
  make -j$J all-gcc; make install-gcc; touch $BLD/done-gcc1
fi

if [ ! -f $BLD/done-newlib ]; then
  step newlib
  mkdir -p $BLD/newlib && cd $BLD/newlib
  CFLAGS_FOR_TARGET="-O2 -ffunction-sections -fdata-sections" \
  $SRC/newlib/configure --disable-newlib-supplied-syscalls --enable-newlib-mb \
    --disable-newlib-wide-orient --enable-newlib-register-fini \
    --target=$target --prefix=$prefix
  make -j$J; make install; touch $BLD/done-newlib
fi

if [ ! -f $BLD/done-gcc2 ]; then
  step gcc stage2
  cd $BLD/gcc
  make -j$J all; make install; touch $BLD/done-gcc2
fi
# GCC installs a limits.h that does not chain to newlib's when newlib's headers were not there at stage 1
# (libnx then misses PATH_MAX): rebuild it the way GCC's own fixincludes would.
GCC_INC=$prefix/lib/gcc/$target/16.1.0/include
cat $SRC/gcc/gcc/limitx.h $SRC/gcc/gcc/glimits.h $SRC/gcc/gcc/limity.h > $GCC_INC/limits.h
step devkitA64 done
$prefix/bin/$target-g++ --version | head -1
