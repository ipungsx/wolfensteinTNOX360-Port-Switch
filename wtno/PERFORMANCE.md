# Render-path performance testing

This branch targets the CPU cost of VT updates and command processing in v0.5.2.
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

After the SDK patches have been applied, run the following from the repository root
with a host C++20 compiler. Set REXSDK_DIR to use a separate patched SDK.

~~~sh
CXX=g++ python3 wtno/tools/test_render_paths.py
~~~

The host test extracts the conversion, dirty strip builder, register batch and
profile logic. It uses a simulated register file and guest CVar sink. It cannot
validate the Switch GPU, texture residency in the game, or actual displayed FPS.

## Frame timing on Switch

Create an empty wtno_perf.flag beside the NRO before launch. Leave telemetria.flag
absent for timings. Look for [wtno-perf] in the INFO log. Remove the flag and
restart after testing. Per-draw format histograms now run only with full telemetry.

Each record covers 300 consecutive swap intervals on the ring thread, including pacing.
Check swaps_s, p95_ms, p99_ms, max_ms and over25ms. draws_ge60 counts frames
classified as gameplay. A 25 ms interval corresponds to 40 swaps/s, 16.67 ms to 60.
These are submission intervals. Check display cadence separately on real hardware.

Compare idle, repeated turns in a new area, sustained fire while stationary, then both
together. Repeat on a warm cache. Discard windows spanning loads or pauses.
Check matching screenshots for delayed texture detail, seams, missing impact marks,
lighting and smoke. Also check for missing or cut-off dialogue during combat.
