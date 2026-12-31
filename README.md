# wtno-nx

Nintendo Switch homebrew port of **Wolfenstein: The New Order** for Xbox 360. ReXGlue v0.10.0 recompiles the game's PowerPC code to C++ on your computer. The Switch build uses the rexglue-sdk-nx runtime and deko3d renderer.

## Support

[Ko-fi](https://ko-fi.com/ipungsx) · [Saweria](https://saweria.co/ipungsx)

[Installation guide](INSTALL.md) · [Performance notes](wtno/PERFORMANCE.md) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [License](LICENSE)

## Features

- **Native Switch renderer (`deko3d`):** Direct Xbox 360 Xenos command-ring translation with ahead-of-time shader library (`wtno_shaders.dslib`), on-console shader cache (`shadercache_dksh.bin`), background shader compilation, hardware occlusion queries (`EVENT_WRITE_ZPD`), and zero-copy frontbuffer presentation.
- **Display & upscaling options:** Built-in **AMD FSR 1.0 (EASU + RCAS)** with selectable sharpness, live **3D render resolution scaling** (50% to 100% while keeping HUD/UI at 720p), optional FXAA, and brightness/gamma controls.
- **Frame rate pacing:** Configurable **FPS lock** (`30 FPS`, `60 FPS`, or `Unlocked`) with real-time simulation pacing below target FPS (`com_fixedTic = 0`).
- **Live in-game graphics & performance menu:** Press **ZL + ZR + Minus** at any time to switch presets (`Xbox 360`, `Balanced`, `Performance`, `Ultra Perf`, `Custom`) or tune shadows, LOD distance, lighting, effects, audio voice limits, reverb, CPU job threads, handheld GPU clock profiles (`384 MHz` / `460 MHz` via Horizon APM), and FPS counter.
- **Full 4-disc support:** Serves Disc 1's shared install packages directly from `disc1/` without a multi-gigabyte copy, and handles disc swaps and relaunches across Discs 1 to 4.
- **ARM64 NEON optimizations:** Native AArch64 NEON hooks for XAudio2 filters and volume matrix mixers (`1->2`, `1->6`, `2->6`, int16/float diagonal, and 1-pole LP), fast guest VMX/vector operations, and virtual texture dirty-tile uploads.

## In-game menu & controls

Launch the homebrew in **title takeover mode** (hold **R** while starting any installed game, then open the Homebrew Menu). Applet mode from the Album does not provide enough memory.

| Input | Action |
| --- | --- |
| **ZL + ZR + Minus** | Open or close the in-game graphics and performance menu |
| **Up / Down** (D-pad or Left Stick) | Select an option row |
| **Left / Right** (D-pad or Left Stick) | Change the selected value (most apply live) |
| **A** | Save settings to `wtno_opciones.toml` next to the NRO |
| **B** | Close the menu |

Options marked with `!` in the menu require saving with **A** and restarting the game to take effect.

## Build and play

You need your own retail Xbox 360 copy **on all four discs**, a computer with the Switch build toolchain (`devkitA64`, `libnx`, `deko3d`, `cmake`, `ninja`, `python3`, `clang >= 19`), and a Nintendo Switch capable of running homebrew. See [INSTALL.md](INSTALL.md) for full prerequisites and step-by-step commands.

1. **Extract all four discs** into separate folders under `game/` (`disc1` through `disc4`) using `wtno/tools/stage_sd.py`. Keep `disc1` on the SD card for shared data; chapters are read from `disc2` through `disc4`.
2. **Generate recompiled C++ sources** from `game/disc1/default.xex`:
   ```sh
   wtno/tools/codegen.sh game/disc1/default.xex
   ```
3. **Build the Switch NRO:**
   ```sh
   wtno/tools/build_linux.sh
   ```
   The compiled binary is written to `wtno/out/sw/wtno.nro`.
4. **Prepare shaders and SD card layout:** Follow the [SD card layout](INSTALL.md#step-6-sd-card-layout) to place `wtno-nx.nro`, `wtno_shaders.dslib`, `shadercache_dksh.bin`, and `game/` under `sdmc:/switch/wtno-nx/`:
   ```text
   sdmc:/switch/wtno-nx/
     wtno-nx.nro
     wtno_shaders.dslib
     shadercache_dksh.bin
     game/
       disc1/
       disc2/
       disc3/
       disc4/
   ```

If the NRO exits cleanly after a disc swap prompt, launch `wtno-nx.nro` again from the Homebrew Menu to continue automatically on the requested disc.

### Updating to 0.6.1

With the toolchain and generated sources already in place, run these commands from the repository root on `main`:

```sh
git pull --ff-only
RECONFIGURE=1 bash wtno/tools/build_linux.sh
```

Copy `wtno/out/sw/wtno.nro` to `sdmc:/switch/wtno-nx/wtno-nx.nro`. Press **ZL + ZR + Minus** in-game to verify the version and commit shown in the menu header. For bug or performance reports, include the chapter, checkpoint, handheld or docked mode, graphics settings, and relevant logs from `sdmc:/switch/wtno-nx/logs/`.

## Project layout

- `wtno/src/` - Switch app entry point, `deko3d` command-ring renderer, in-game overlay menu, multi-disc handler, shader library loader, and ARM64 NEON CPU/XAudio2 hooks.
- `wtno/tools/` - Build scripts (`build_linux.sh`, `codegen.sh`), XGD3 disc extractor (`stage_sd.py`), guest codegen fastpath scripts, and host unit tests (`test_*.py`).
- `wtno/sdk-patches/` - Ordered patch series applied to the `sdk/` submodule (`rexglue-sdk-nx`).
- `shaders/` - Offline Xenos shader translator (`XenosRecomp`), library packer (`ds_empaquetar`), and `dksh` cache builder.
- `toolchain/` & `tools/` - Scripts and CMake toolchain file for `devkitA64` and `libnx`.

## Credits

- **[ipungsx](https://github.com/ipungsx)** maintains wtno-nx. The Switch integration, build scripts, and shader tools build on [condemned-nx](https://github.com/ipungsx/condemnedCOx360-Port-Switch) and [ds2-nx](https://github.com/VasilkovND/ds2-nx) by VasilkovND, with earlier work from [NFSMW-NX](https://github.com/StevensND/nfsmw-nx) by StevensND.
- **Recompilation and runtime** use [ReXGlue](https://github.com/rexglue/rexglue-sdk) by Tom Clay and contributors, including work from [Xenia](https://xenia.jp), and the [Switch SDK fork](https://github.com/nx-mod/rexglue-sdk-nx) by nx-mod.
- **Switch graphics and shaders** use [devkitPro](https://devkitpro.org/), [libnx](https://github.com/switchbrew/libnx), [deko3d](https://github.com/devkitPro/deko3d), [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) by hedge-dev, and the `uam` integration from [SwitchWakerHD](https://github.com/centollOS/SwitchWakerHD).
- **CPU optimizations** adapt techniques from [ChanseyIsTheBest's Renut NX tools](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base/tree/172efc30b51b4504cd4f0ffca8dba616945d6997/tools). The port uses [SIMDe](https://github.com/simd-everywhere/simde) and ARM NEON for vector operations.
- **Media decoding and decompression** use [FFmpeg](https://ffmpeg.org/) and [libmspack](https://www.cabextract.org.uk/libmspack/).

## Licensing and legal

The port's source is licensed under [GPL-3.0](LICENSE). The [Switch SDK and its changes](https://github.com/nx-mod/rexglue-sdk-nx/blob/f961303/LICENSE) use BSD-3-Clause. The [XenosRecomp shader translator and its changes](shaders/LICENSE.md) use MIT. Other components retain their own licenses. See [third-party notices](THIRD_PARTY_NOTICES.md) for attributions and LGPL library build notes.

This repository provides source code, scripts, and patches only. Game code, assets, and shaders remain the property of their respective rights holders. The source licenses do not grant rights to redistribute game content. Build locally from your own legally obtained discs, and keep disc images, extracted files, generated game C++, game-derived NROs, shader dumps, libraries, and caches out of public uploads and issue reports.

This unofficial fan project is independent of MachineGames, Bethesda Softworks, ZeniMax Media, Microsoft, and Nintendo. All trademarks belong to their respective owners.
