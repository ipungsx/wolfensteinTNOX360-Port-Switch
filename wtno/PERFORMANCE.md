# Render-path performance testing

Version 0.6.0 fixes the loading-screen idle hang and Main Menu flicker glitch
while eliminating major combat CPU bottlenecks without sacrificing visual
quality. The graphics menu (ZL + ZR + Minus) shows the configured version and
commit. Use `RECONFIGURE=1 wtno/tools/build_linux.sh` after switching commits
to refresh the Git ID in a cached build.

## Fixes and combat CPU changes in 0.6.0

- **Loading idle hang fix (`wtno_gpu.cpp`, `wtno_menu.cpp`):** Count real
  rendered draws (`frame_.sent_draws`, excluding clears and D3D null VS) with
  15-frame enter (`>= 80`) / 3-frame exit (`< 60`) hysteresis so Main Menu
  (~40 real draws) never trips 3D gameplay throttles before level loading.
  Capture the guest engine's true stock values (`vt_maxPPF`,
  `s_maxEmitterChannels`, `s_reverb`, `jobs_numThreads`) on first swap and
  leave boot, menu, and loading screens untouched.
- **Main Menu flicker fix (`wtno_app.h`, `wtno_gpu.cpp`):** Set
  `nfsmw_dk_geometria_confianza = 1` so dynamic Scaleform/UI vertex buffers are
  never bound stale on alternating frames, and preserve depth on mode-5
  stencil-only clears (`depthcontrol 0x8701`).
- **Combat CPU optimizations (`wtno_menu.cpp`, `guest_workers.py`,
  `guest_fastpaths.py`, `wtno_cpu.cpp`):**
  - Set `CVAR_MODIFIED` (`0x20000` at `0x835161CC`) when updating
    `jobs_numThreads` so `idParallelJobManager` (`sub_82E28B38`) actually
    applies `wtno_job_threads = 2` during 3D gameplay while keeping stock
    workers during loading.
  - Match ReXGlue v0.10.0 `std::atomic::compare_exchange_strong` (with MSR lock
    wrappers) in `guest_workers.py::interlocked()`, activating 245 ARM64
    `ldaxr`/`stlxr` atomic loops (`221 AddBE32` + `24 ExchangeBE32`).
  - Replace `simde_mm_pause();` after `// db16cyc` with cooperative
    `wtno::vmx::DelayHint()` across 13 spin-wait sites in 10 XAudio2 and
    engine/job functions (excluding `sub_82E8FC50`).
  - Add 6 native ARM64 NEON XAudio2 volume/LP mixer hooks: `sub_82F62280`
    (float 1->2), `sub_82F62468` (float 1->6), `sub_82F62878` (float 2->6),
    `sub_82F64B30` (int16 1->6), `sub_82F64F78` (int16 diagonal), and
    `sub_82F74490` (1-pole LP + 1->2).

## Combat CPU changes in 0.5.9

Compare with 0.5.8 at 0877e72f21. Build with the existing generated guest,
devkitPro and SDK patch series through 0060. From the repository root run
`RECONFIGURE=1 bash wtno/tools/build_linux.sh`. The Switch build enables
WTNO_FAST_GUEST by default. Only the build mirror changes. The original
generated sources and the game data stay in place.

The four busiest XThread workers together accounted for about half the
process CPU time in a prior 60-second sample. The sample lacked function
addresses and predates this version. It cannot establish which loops run
in a given fight. Check the configure counts for the transformations below.
A zero or absent count means that path was not applied. A match only proves
the code exists in the binary's inputs.

- The interlocked_add and interlocked_exchange passes recognize complete
  32-bit retry loops with a stable pointer and operand. They preserve the
  successful reservation, full register result and CR0. Other sequences
  keep the existing store-conditional implementation.
- worker_loops keeps repeated wide register uses local within single-exit
  loops, including those inside functions that call out elsewhere. A leading
  floating-point flush mode check can move outside the loop if its mode
  stays constant. Narrow-only register accesses stay with the compiler.
- poll_zero can request a 10 microsecond wait after 1,024 identical nonzero
  reads in a plain wait-for-zero loop. Changes restart the counter. The
  kernel checks the word before sleeping and the guest rechecks on return.
  Unaligned addresses, MMIO, interrupt guards and the ring hook are excluded.
  Ordinary guest writes do not signal the kernel. Scheduling can add latency.
- pack_color, pack_2101010, pack_half and unpack_half use NEON with the
  pinned emitter's lane order, truncation and special cases. The half packer
  skips aliased registers. Guest scratch results and untouched lanes survive.
- The XAudio2 matrix mixer batches four mono or stereo frames when stores
  cannot overwrite later inputs. Overlapping buffers and tails keep the
  sequential calculation where needed. Fixed loop bounds specialize 5.1
  input to stereo or 5.1 output. Voice count, filters and gain ramps stay
  unchanged.

The guest passes adapt ideas from the
[Renut NX tools](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base/tree/172efc30b51b4504cd4f0ffca8dba616945d6997/tools)
to ReXGlue v0.10.0. There are no changes to the clock, renderer, simulation
rate or frame cap. On Switch, use SYSTEM clocks, no external overrides and
FPS LOCK 60. Verify the version in the menu. Repeat the same moving crowd
and sustained firefight after warming the cache. Compare p95, p99, maximum
swap intervals and over25ms, and check for missed sounds or visual defects.
A stable 60 FPS requires 16.67 ms per frame. No on-device result is available.

### Isolated ARM64 checks

Dynamic instructions in each tested routine using Linux GCC 14.2 at -O3
and QEMU Cortex-A57. Vertex inputs use bit patterns 0x40400003 through
0x40400006. Mixer rows accumulate 128 audio frames into an existing buffer.
Checksums matched for each pair. The counts exclude the rest of the game.
They do not measure elapsed time, CPU share or FPS on hardware.

| Operation | 0.5.8 | 0.5.9 |
| --- | ---: | ---: |
| Pack color | 56 | 14 |
| Pack 2:10:10:10 | 56 | 19 |
| Pack two half values | 51 | 41 |
| Unpack two half values | 25 | 21 |
| Pack four half values | 99 | 41 |
| Unpack four half values | 44 | 19 |
| Mono to mono | 4413 | 600 |
| Stereo to stereo | 8911 | 912 |
| Stereo to stereo with ramp | 10220 | 1335 |
| Mono to 5.1 | 3045 | 3045 |
| Stereo to 5.1 | 3857 | 3856 |
| 5.1 to stereo | 17151 | 7448 |
| 5.1 to 5.1 | 39315 | 17437 |

The tests cover 49,152 register and memory comparisons, 65,536 contended
increments across four threads, 7,525 polling cases, 3,407,872 vertex
comparisons and 13,312 audio matrices. For the ARM64 checks install the
cross compiler, binutils, SIMDe headers and QEMU user-mode tools. Use your
toolchain's include path for SIMDe if it is outside the sysroot.

~~~sh
python3 -B wtno/tools/test_guest_fastpaths.py
python3 -B wtno/tools/test_guest_workers.py
python3 -B wtno/tools/test_voice_mix.py
python3 -B wtno/tools/test_ring_progress.py
(
  set -e
  export CXX=aarch64-linux-gnu-g++ NM=aarch64-linux-gnu-nm
  export TEST_CXXFLAGS="-static -mtune=cortex-a57 -march=armv8-a+crc+crypto -mno-outline-atomics"
  export TEST_RUNNER="qemu-aarch64 -cpu cortex-a57"
  python3 -B wtno/tools/test_guest_workers.py
  python3 -B wtno/tools/test_vertex_formats.py
  python3 -B wtno/tools/test_voice_mix.py
  TEST_CXXFLAGS="$TEST_CXXFLAGS -ffp-contract=off" python3 -B wtno/tools/test_voice_mix.py
  python3 -B wtno/tools/trace_vertex_formats.py
  old=$(mktemp)
  trap 'rm -f "$old"' EXIT
  git show 0877e72f21:wtno/src/wtno_cpu.cpp > "$old"
  python3 -B wtno/tools/trace_voice_mix.py "$old"
  python3 -B wtno/tools/trace_voice_mix.py
)
~~~

## Geometry and shader updates in 0.5.8

The new work targets CPU submission during motion and combat. It changes no
clock request, draw count, animation frequency, graphics preset or frame cap.
It adds no frames. For a clean comparison, use 0.5.7 at 13dba42918 and this
build at the same checkpoint. Check the version in the graphics menu. In
particular, repeat the view toward the crew and then the view out of the
cockpit, followed by the same sustained firefight with a warm shader cache.
Compare the p95 and p99 swap intervals, changes of view, weapon effects,
moving meshes and shadows. There is no on-device FPS result for 0.5.8 yet.

From the repository root run `RECONFIGURE=1 bash wtno/tools/build_linux.sh`.
A stamped SDK at 0057, 0058 or 0059 can advance to 0060 if the affected
files match the expected revisions. Keep any modified SDK in a separate
checkout. The build still needs the locally generated guest and devkitPro.

- The PM4 reader converts contiguous words in groups of four and splits
  immediate shader code at a ring wrap. The constant bank path still
  counts each changed word. Other register writes keep their side effects.
- Patch 0060 converts eight indices per NEON group on the 32-bit output
  path. It respects paired halfword order, the original restart test and
  the 24-bit offset wrap. The scalar tail preserves the odd page-end case.
  Ring uploads reuse the earlier vertex bounds. Geometry store admission
  still computes and saves bounds together with the converted indices.
- Shader constant comparisons track runs across eight-register groups.
  The same offsets and payloads go to deko3d, in order. After the first
  full upload, the shared block omits comparisons of its 64 leading zero
  words. This assumes the shared layout in this pinned SDK.
- The generated mirror keeps the original rounding of stfs/stfsx, then
  reverses and stores the float in the SIMD register file. Partial vector
  stores into ordinary RAM use disjoint chunks with no destination reads.
  Other ranges keep the original byte loop. Check the store_float and
  store_partial counts at configure time. An absent pattern has no effect.

### Isolated conversion test

AArch64 instructions in the 32-bit output conversion of 4096 indices,
including vertex range calculation. Each input used an offset of 0xFFFFFE.
The 16-bit input used k8in16 and the 32-bit input used k8in32. These
tests exclude the common direct 16-bit output path. GCC 14.2 at -O3 under
QEMU Cortex-A57 gave matching checksums for each pair. This measures
instructions inside one routine. Its share of a full frame on Switch is
unknown and no frame time or game FPS can be inferred from the counts.

| Input | Primitive restart | 0.5.7 | 0.5.8 |
| --- | --- | ---: | ---: |
| 16-bit | Off | 102415 | 10786 |
| 16-bit | On | 100835 | 14883 |
| 32-bit | Off | 77837 | 12835 |
| 32-bit | On | 76890 | 15909 |

Run the following after applying patch 0060. The first two commands use
a Linux host compiler by default. The trace uses an AArch64 Linux GCC
toolchain and QEMU. The comparison copies one file into a temporary tree
and reverses 0060 on that copy. It leaves the build SDK intact.

~~~sh
python3 -B wtno/tools/test_draw_paths.py
python3 -B wtno/tools/test_render_paths.py
old=$(mktemp -d)
mkdir -p "$old/src/x360/deko"
cp sdk/src/x360/deko/dibujos.cpp "$old/src/x360/deko/"
git -C "$old" apply -R "$PWD"/wtno/sdk-patches/0060-deko3d-draw-data.patch
export TEST_CXXFLAGS="-static -mtune=cortex-a57 -march=armv8-a+crc+crypto -mno-outline-atomics"
python3 -B wtno/tools/trace_draw_paths.py "$old"
python3 -B wtno/tools/trace_draw_paths.py
CXX=aarch64-linux-gnu-g++ TEST_RUNNER="qemu-aarch64 -cpu cortex-a57" python3 -B wtno/tools/test_draw_paths.py
~~~

## Combat CPU changes in 0.5.7

Rebuild with `RECONFIGURE=1 bash wtno/tools/build_linux.sh` from the repo root.
The script can upgrade the previous 0057 and 0058 patch series when the stamp
matches and the affected SDK files match the pinned sources. Preserve local
changes and use a separate clean checkout if an upgrade check fails.

- sub_82F60D98 computes six output channels with a four-lane vector and a
  two-lane vector for mono and stereo input. It keeps frame order for overlapping
  buffers, separates the final addition from the rounded product and uses the
  same per-frame gain ramp. Other channel layouts keep their previous path.
- SDK patch 0059 packs a frame contained in a single XMA packet directly into
  the decoder input, with zero padding. Split packets keep their existing path.
  The decoder history, voice cap, reverb and audio queue length are unchanged.
- In the generated guest mirror, selected leaf functions with backward branches
  use local copies of frequently accessed registers. Calls into guest code,
  MMIO macros, interrupt-lock regions and polling hooks exclude the function.
  Each early return and the fall-through exit restore the register values.
  store_conditional uses strong sequentially consistent compare-exchange.
  Other substitutions cover one-source byte permutations, partial vector loads
  and saturating conversions to signed and unsigned integers. See the Renut
  tools linked below, especially leaf_locals.py, vperm_one_source.py and
  guest_cas.py. Check the configure counts to see which forms occurred.
- No changes to the renderer, game simulation rate, graphics settings or clocks.

### Isolated mixer comparison

Dynamic AArch64 instructions within sub_82F60D98 for 128 input frames mixed
into an existing 5.1 output. GCC 14.2 at -O3, QEMU user-mode Cortex-A57.
Output checksums matched in each pair. These counts exclude the rest of
the game and do not predict FPS or elapsed time on the console.

| Input | Gain | 0.5.6 | 0.5.7 |
| --- | --- | ---: | ---: |
| Mono | Constant | 7899 | 3045 |
| Mono | Ramp | 8847 | 3727 |
| Stereo | Constant | 9228 | 3857 |
| Stereo | Ramp | 11114 | 5096 |

Run the packet test after applying the SDK patches. The mixer and packet
tests use a host compiler by default. The trace requires an ARM64 Linux cross
compiler, matching nm and qemu-aarch64. Override CXX, NM and TEST_RUNNER
as needed. The generated guest and console are unnecessary for these tests.

~~~sh
python3 wtno/tools/test_voice_mix.py
python3 wtno/tools/test_xma_packet.py
git show 0ecc728c:wtno/src/wtno_cpu.cpp > /tmp/wtno_cpu_056.cpp
export TEST_CXXFLAGS="-static -mtune=cortex-a57 -march=armv8-a+crc+crypto -mno-outline-atomics"
python3 -B wtno/tools/trace_voice_mix.py /tmp/wtno_cpu_056.cpp
python3 -B wtno/tools/trace_voice_mix.py
~~~

For a hardware comparison, repeat the approach to the room with enemies
before firing, then fire continuously from the same spot. Compare both
segments at matching system clocks and settings. Record p95 and p99 swap
intervals and check the displayed frames, audible dialogue and impact sounds.
No on-device 0.5.7 performance measurement is available yet.

## CPU and texture changes in 0.5.6

A fresh handheld configuration uses **GPU (HANDHELD) = SYSTEM**. Existing
settings remain active until changed. For a system-clock run, choose SYSTEM
in the menu, save and restart, with external clock overrides disabled.
Keep FPS LOCK at 60. The patch adds no synthetic frames or clock boost.
60 frames/s requires a 16.67 ms frame interval on the device. Host tests
check correctness only. No Switch frame-rate result is available for this build.

The build adapts techniques from the
[Renut NX tools at 7605338](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base/tree/76053388684824277904b3d18497de1b6939959b/tools)
to the ReXGlue v0.10.0 emitter. All addresses and registers come from the local
WTNO translation. No game-specific addresses or training profiles are imported.

- Inspired by spin_waits.py, a plain load, compare-immediate and branch-back on
  equality can request a 10 microsecond kernel wait after 256 equal reads.
  The kernel checks the native byte order. The loop rechecks guest memory on
  every return. Guest writes do not signal the wait and scheduling may add latency.
  MMIO macros, pointer walks, interrupt guards and the D3D hook stay out.
- Following float_loads.py, a four-byte float load and endian reversal use
  the FP register file. The original double conversion stays in place.
  The vector methods in vec_shift_whole.py, vec_lane_index.py and
  vupkd3d_neon.py informed the word shifts, lane extraction and color unpack.
  Check the configure counts for poll_word, load_float, shift_right, store_lane
  and unpack_color. A missing or zero count means no substitutions for that pattern.
- SDK patch 0058 expands eight RGB565 pixels to RGBA16 per NEON iteration.
  Eligible linear mips go straight to the upload ring with the existing pitch
  and packed offsets. Padded destinations and unsupported layouts retain the
  original path. The number of levels and texture update policy are unchanged.

The Linux builder recognizes the 0057 patch stamp and verifies the previous
texture source before applying 0058. A fresh SDK also works. Run from the
repo root with a generated guest and the normal devkitPro toolchain.

~~~sh
RECONFIGURE=1 bash wtno/tools/build_linux.sh
~~~

The guest transformation test now also needs a C++20 host compiler. The
render test supports TEST_CXXFLAGS and TEST_RUNNER for cross-compilation.
To isolate guest changes, compare against a build with WTNO_FAST_GUEST
disabled. To include the texture change in the comparison, use a separate
0.5.5 checkout at the same clock settings.

## Recompiled guest CPU paths in 0.5.5

Switch builds enable WTNO_FAST_GUEST by default. No flags on the SD card are
needed. Reconfigure once after updating. The first build will recompile guest
translation units. Keep enough disk space for an additional build-time copy of
the affected C++ files. The original generated files stay in place.

~~~sh
RECONFIGURE=1 wtno/tools/build_linux.sh
~~~

Check the configure output for `wtno: fast guest paths`. Counts are matched
source sites, independent of how frequently the game executes them. The build
mirror substitutes ARM64 NEON for exact integer operations including full
vector byte reversal, byte permutation, shifts, signed rounded average and
unsigned comparison. Partial loads and floating-point math retain their SDK
implementations. When a compiler emits empty db16cyc hints, repeated bursts can
yield to runnable peers. The existing D3D wait hook retains its own backoff.
To compare builds, reconfigure with -DWTNO_FAST_GUEST=OFF and rebuild.

Run the source transformation tests with Python. On an AArch64 test system,
compile tools/test_guest_neon.cpp with C++23, the wtno/src include path and
the SDK and SIMDe include paths. The test compares all 128 bits against the
SDK for 65,536 cases per operation. Use a separate Switch run to measure
actual frame times and check camera pans and firefights at the same settings.

~~~sh
python3 -B wtno/tools/test_guest_fastpaths.py
~~~

## CPU changes in 0.5.4

The Switch build with GCC 11+ inlines ARMv8.0 atomic sequences for the recompiled
game. This removes runtime helper dispatch where GCC would otherwise emit it.
Changing this option recompiles the generated code. Use -DWTNO_INLINE_ATOMICS=OFF
at CMake configure time for an A/B test. The guest settings sync still checks the
mapped values on each swap, including after a level reload. It only stores changes.

## Settings and compatibility

- Keep **LIMIT VT UPDATES** off (default). This preserves the effective 16-page budget
  of v0.5.2 even if an old options file contains a one-page limit. Selecting a preset
  also turns the limiter off. The separate page count only applies with the limiter on.
- The frame classification now uses the draw count before the tracing reset. The existing
  threshold of 60 draws is a heuristic. Check transitions, cutscenes and busy menus.
  Gameplay applies the configured voices and reverb (Balanced 24/off). Loading uses
  48/on. To compare without the audio change, use 48 voices in the options file
  and turn reverb on. The menu rounds custom counts when saving.
- If Performance previously saved 16 voices instead of 20, reselect it and save once.
- Use a fresh checkout with a clean SDK submodule at f961303. The SDK patch series
  changed. The build script checks the patch stamp and will reject an already modified
  SDK with a different stamp. Keep any local SDK work in its own checkout.
- Follow the repository installation guide for code generation and building.

## Verification

Run the first two tests from the repository root with a host C++23 compiler.
They use deterministic stand-ins for ring wakeups, query completion and shader
registration, and a scalar audio reference. The last test requires the patched SDK.
Set REXSDK_DIR to use a separate patched SDK.

~~~sh
CXX=g++ python3 wtno/tools/test_ring_progress.py
CXX=g++ python3 wtno/tools/test_voice_mix.py
CXX=g++ python3 wtno/tools/test_render_paths.py
~~~

The last test extracts the conversion, dirty strip builder, register batch and
profile logic. It uses a simulated register file and guest CVar sink. It cannot
validate the Switch GPU, texture residency in the game, or actual displayed FPS.

## Frame timing on Switch

Create an empty wtno_perf.flag beside the NRO before launch. Leave telemetria.flag
absent for timings. Read logs/rex/wtno_perf.log or look for [wtno-perf] in the INFO log.
The dedicated file starts with the build ID, is replaced at the next profiled launch
and receives the timing records on the SDK's SD writer thread. Remove the flag and
restart after testing. Per-draw format histograms now run only with full telemetry.

Every 60 swaps, mean_ms is the mean interval. The other times are mean wall
times per swap spent waiting for command data (ring_idle_ms), waiting for uploads
(uploads_ms), presenting (present_ms), pacing (pace_ms) and waiting inside a PM4
register or memory poll (reg_mem_ms). Preemption can increase any of these.
The remaining time includes packet decoding, draw submission and other ring work.

- High ring_idle_ms suggests looking at the game threads feeding the ring. It
  can also include time waiting for occlusion results. Check partials (incomplete
  packet encounters) and zpd_polls (forced completion checks, not actual submits).
- High uploads_ms or present_ms points to a renderer wait. Compare the same
  camera path twice before drawing conclusions about streaming.
- ps_hits and ps_words_saved count cached pixel shader loads and avoided word
  conversions per window. They do not measure GPU execution time.

A separate record covers 300 consecutive swap intervals on the ring thread, including pacing.
Check swaps_s, p95_ms, p99_ms, max_ms and over25ms. draws_ge60 counts frames
classified as gameplay. A 25 ms interval corresponds to 40 swaps/s, 16.67 ms to 60.
These are submission intervals. Check display cadence separately on real hardware.

Compare idle, repeated turns in a new area, sustained fire while stationary, then both
together. Repeat on a warm cache. Discard windows spanning loads or pauses.
Check matching screenshots for delayed texture detail, seams, missing impact marks,
lighting and smoke. Also check for missing or cut-off dialogue during combat.

## Find CPU hotspots on Switch

For a separate diagnostic run, place an empty wtno_cpu.flag beside the NRO.
Leave telemetria.flag absent. The CPU flag enables the timing file too. After
about ten seconds the ring thread enables the SDK stack sampler once. This
pauses individual threads briefly and can affect FPS. Measure baseline speed
in a separate run with only wtno_perf.flag.

Reproduce the slowdown for 60 seconds. Copy logs/rex/rex_perfil.log and
logs/rex/wtno_perf.log before launching again. Remove wtno_cpu.flag and
restart to stop sampling. Keep the original unstripped executable on the build
machine. A rebuild can change function addresses even at the same commit.

From the repository root, use the last six ten-second windows of the captured
profile. Adjust --last if the action occurred earlier. The command assumes
the copied log is in the current directory.

~~~sh
python3 wtno/tools/profile_cpu.py rex_perfil.log --last 6 --elf wtno/out/sw/wtno > hotspots.txt
~~~

The ELF must match the NRO exactly. Use --addr2line to specify the devkitA64
tool if needed. Omit --elf for thread totals and raw offsets. Share hotspots.txt
and wtno_perf.log for diagnosis. No executable or game files are needed.

Thread CPU uses 100% per core. Share is relative to all reported process CPU.
PC hits are estimates from rounded, truncated histograms that omit kernel waits.
Use them to rank functions within one thread. A thread name or ID alone cannot
establish whether it was transcoding textures, simulating gameplay or polling.
