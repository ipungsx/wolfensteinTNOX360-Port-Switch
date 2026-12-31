# Installing wtno-nx 0.5.9

Build the Switch homebrew application locally from your own four retail Xbox 360 discs. The first installation also requires a shader capture on the console. Keep the game files, generated C++, NRO and shader data private.

## Updating from 0.5.8

Keep your game folders, saves, settings and working shader files. Back up the current NRO. With the existing generated sources and toolchain, run the following from the repository root on `main`.

```sh
git pull --ff-only
RECONFIGURE=1 bash wtno/tools/build_linux.sh
```

Replace only `sdmc:/switch/wtno-nx/wtno-nx.nro` with the new `wtno/out/sw/wtno.nro`. Check the version and commit with **ZL + ZR + Minus**. The first rebuild may recompile many files. The ARM64 optimizations run on a build copy of the generated sources.

## First installation

- **Console** — A Switch with a working Homebrew Menu and title takeover. Allow space on the SD card for all four extracted disc folders, shader files, saves and logs.
- **Build computer** — Use x86-64 Linux with Bash, Git, Python 3.10+, CMake 3.25+, Ninja, Clang and Clang++ 19 or newer. Keep room for the extracted data, SDK, generated sources and build directory.
- **Switch tools** — Install [devkitPro](https://devkitpro.org/wiki/Getting_Started), then run `sudo dkp-pacman -S switch-dev deko3d`. If installed outside `/opt/devkitpro`, set `DEVKITPRO` to your installation path.
- **Shader tools** — Put [dxc](https://github.com/microsoft/DirectXShaderCompiler) and [spirv-val](https://github.com/KhronosGroup/SPIRV-Tools) on your PATH.

```sh
git clone --recursive https://github.com/ipungsx/wolfensteinTNOX360-Port-Switch.git wtno-nx
cd wtno-nx
```

Run the remaining computer commands from this directory.

## Step 1. Extract all four discs

Change the ISO paths to match your files. The extraction tool identifies each disc by its `dvdN.discid` marker.

```sh
for n in 1 2 3 4; do
  python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc $n).iso" -o game || break
done
```

Check that `game/disc1` through `game/disc4` each contain `default.xex` and their own disc marker. Keep the folders separate because files with identical names can have different contents. Disc 1 supplies shared data throughout the game. Discs 2, 3 and 4 cover chapters 1–4, 5–11 and 12–16 respectively.

A SHA-256 warning means the executable differs from the tested retail revision. Verify the disc before continuing. A different revision may need changes to the recompilation manifest.

## Step 2. Generate the game sources

```sh
bash wtno/tools/codegen.sh game/disc1/default.xex
```

The script builds ReXGlue v0.10.0 if needed. Check for `wtno/recomp/generated/default/sources.cmake` before continuing.

## Step 3. Build the Switch application

```sh
RECONFIGURE=1 bash wtno/tools/build_linux.sh
```

The script prepares the SDK dependencies, applies the repository patches through 0060 and builds `wtno/out/sw/wtno.nro`. If the build runs out of memory, retry with `JOBS=2` before the command. If the SDK patch check fails, preserve any local edits and use a clean checkout with the pinned SDK.

Copy the NRO to `sdmc:/switch/wtno-nx/wtno-nx.nro` and copy the entire `game/` folder beside it. The two shader files in Step 6 will be created later.

## Step 4. Collect shaders on the console

**Automatic shader dumping is off by default.** For the capture run, add or update this top-level setting in `sdmc:/switch/wtno-nx/wtno.toml`. Keep any existing settings.

```toml
wtno_shader_dump = true
```

1. Hold **R** while launching a game to enter the Homebrew Menu in title takeover mode. Album applet mode provides too little memory.
2. Start wtno-nx. The display may stay black during the first capture. Allow a few minutes for the SD writes, then close the application before removing the card.
3. Check for `vs_*.bin` and `ps_*.bin` under `sdmc:/switch/wtno-nx/shaders_dump/`. Copy the folder to `shaders_dump/` in your checkout. If it is empty, check the configuration filename, title takeover and logs before proceeding.
4. Set `wtno_shader_dump = false` for normal play. For a later capture, merge new files into the original collection and rebuild both outputs.

## Step 5. Build the shader library

```sh
DXC="$(command -v dxc)" VAL="$(command -v spirv-val)" DKSH=1 \
  bash shaders/build_library.sh shaders_dump shaders_out
```

Check the compilation summary, `shaders_out/err/` and `shaders_out/dksh.log`. If variants fail, inspect `shaders_out/dksh.tsv`. The script can produce a partial library even after some shaders fail. Copy both output files below from `shaders_out/` beside the NRO.

## Step 6. SD card layout

| Path relative to `sdmc:/switch/wtno-nx/` | Contents |
|---|---|
| `wtno-nx.nro` | Renamed application from Step 3 |
| `wtno_shaders.dslib` | Shader library from Step 5 |
| `shadercache_dksh.bin` | Matching DKSH cache from Step 5 |
| `game/disc1/` through `game/disc4/` | Four separate disc folders from Step 1 |

Launch again using title takeover. If the screen stays black, check that both shader outputs are beside the NRO and review the translation errors from Step 5.

## Playing and reporting issues

- **Disc changes** — If the application closes after a swap, launch it again. Keep `wtno_disco.txt` and `wtno_relanzar.bin` intact so the port can resume on the requested disc.
- **Graphics** — Open **ZL + ZR + Minus** and press **A** to save choices to `wtno_opciones.toml`. Saved menu values override matching settings in `wtno.toml`. For stock-clock testing select **GPU (HANDHELD) = SYSTEM**, disable external overrides, save and restart. **FPS LOCK = 60 FPS** sets a target. Combat performance can vary.
- **Frame timing** — Create an empty `wtno_perf.flag` beside the NRO before launch. Reproduce the issue, then copy `logs/rex/wtno_perf.log` before the next launch. Remove the flag after testing.
- **CPU profiling** — Use `wtno_cpu.flag` in a separate run. Sampling can affect frame rates. See [performance notes](wtno/PERFORMANCE.md) for the matching executable and log analysis. Include your build, location, console mode and settings in the report.
