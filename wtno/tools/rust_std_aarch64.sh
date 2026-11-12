#!/usr/bin/env bash
# The aarch64-unknown-linux-gnu std for the installed rustc, built from source (when rustup cannot download the
# target): the library/ of the rustc release into the toolchain's rust-src, then -Zbuild-std, then its rlibs into the
# sysroot. Mesa's NAK is compiled for that target and linked into the NRO.
set -euo pipefail
VER=$(rustc --version | awk '{print $2}')
SYS=$(rustc --print sysroot)
W=$(mktemp -d)
git clone -q --depth 1 --filter=blob:none --sparse --branch "$VER" https://github.com/rust-lang/rust "$W/rust"
git -C "$W/rust" sparse-checkout set library
BT=$(git -C "$W/rust" ls-tree HEAD library/backtrace | awk '{print $3}')
rmdir "$W/rust/library/backtrace"
git clone -q https://github.com/rust-lang/backtrace-rs "$W/rust/library/backtrace"
git -C "$W/rust/library/backtrace" checkout -q "$BT"
mkdir -p "$SYS/lib/rustlib/src/rust"
rm -rf "$SYS/lib/rustlib/src/rust/library"
cp -r "$W/rust/library" "$SYS/lib/rustlib/src/rust/library"
mkdir -p "$W/dummy/src"
printf '[package]\nname = "dummy"\nversion = "0.1.0"\nedition = "2021"\n[lib]\ncrate-type = ["rlib"]\n' > "$W/dummy/Cargo.toml"
echo 'pub fn f() -> usize { std::env::args().count() }' > "$W/dummy/src/lib.rs"
(cd "$W/dummy" && RUSTC_BOOTSTRAP=1 cargo build -q --release -Zbuild-std=std,panic_abort,panic_unwind,proc_macro \
   --target aarch64-unknown-linux-gnu)
mkdir -p "$SYS/lib/rustlib/aarch64-unknown-linux-gnu/lib"
cp "$W"/dummy/target/aarch64-unknown-linux-gnu/release/deps/*.rlib "$SYS/lib/rustlib/aarch64-unknown-linux-gnu/lib/"
rm -f "$SYS"/lib/rustlib/aarch64-unknown-linux-gnu/lib/libdummy-*.rlib
rm -rf "$W"
