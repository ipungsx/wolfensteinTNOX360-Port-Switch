# Render-path performance testing

Version 0.5.3 on this branch targets the CPU cost of command processing, virtual
texture updates and mixing voices during combat. The graphics menu (ZL + ZR + Minus)
shows the configured version and commit. Use RECONFIGURE=1 wtno/tools/build_linux.sh
after switching commits to refresh the Git ID in a cached build.
Use the same graphics preset, clock, checkpoint and shader cache for each comparison.
There are no changes to resolution, shadows, LOD, filtering, particles, lighting, distortion,
decal collision, mip selection or the frequency of texture checks.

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
absent for timings. Look for [wtno-perf] in the INFO log. Remove the flag and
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
