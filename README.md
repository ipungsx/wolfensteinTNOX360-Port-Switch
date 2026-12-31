# wtno-nx

## Support

[Ko-fi](https://ko-fi.com/ipungsx) · [Saweria](https://saweria.co/ipungsx)

An experimental Nintendo Switch homebrew port of **Wolfenstein: The New Order** for Xbox 360. ReXGlue v0.10.0 recompiles the game's PowerPC code to C++ on your computer. The Switch build uses the rexglue-sdk-nx runtime and deko3d renderer.

[Installation guide](INSTALL.md) · [Performance notes](wtno/PERFORMANCE.md) · [Third-party notices](THIRD_PARTY_NOTICES.md)

## Current status

**[Version 0.5.9](wtno/CMakeLists.txt) · Work in progress**

- The game boots, reaches the main menu, switches to Disc 2 and enters Chapter 1 gameplay. A full campaign playthrough remains unverified.
- Heavy combat and scenes with many moving objects can still drop below 30 FPS on earlier builds. Version 0.5.9 targets CPU work in game threads, vertex conversion and audio mixing. It keeps the existing graphics settings and clock policy.
- **60 FPS at system clocks remains a target.** The ARM64 tests in the [performance notes](wtno/PERFORMANCE.md) measure individual routines. On-device frame rates for 0.5.9 are still unverified.

## Build and play

You need your own retail Xbox 360 copy **on all four discs**, a computer with the Switch build tools and a Switch capable of running homebrew. Follow [INSTALL.md](INSTALL.md) for prerequisites and commands.

1. Extract each disc into its own folder under `game/`. Keep `disc1` on the SD card for shared data. The game reads chapters from `disc2` through `disc4`.
2. Generate the C++ sources from `game/disc1/default.xex` and build the NRO.
3. Launch through the Homebrew Menu in title takeover mode by holding **R** while starting a game. Collect shaders on the console, then build the shader library and cache on your computer.
4. Follow the [SD card layout](INSTALL.md#step-6-sd-card-layout) to place `wtno-nx.nro`, `wtno_shaders.dslib`, `shadercache_dksh.bin` and `game/` together under `sdmc:/switch/wtno-nx/`.

If the NRO exits after a disc change, launch it again to continue on the requested disc.

### Updating from 0.5.8

With the toolchain and generated sources already in place, run these commands from the repository root on `main`.

```sh
git pull --ff-only
RECONFIGURE=1 bash wtno/tools/build_linux.sh
```

Copy `wtno/out/sw/wtno.nro` to `sdmc:/switch/wtno-nx/wtno-nx.nro`. Press **ZL + ZR + Minus** in-game to check the version and commit. For performance reports, include the chapter, checkpoint, handheld or docked mode, graphics settings and relevant logs from `sdmc:/switch/wtno-nx/logs/`.

## Credits

- **[ipungsx](https://github.com/ipungsx)** maintains wtno-nx. The Switch integration, build scripts and shader tools build on [condemned-nx](https://github.com/ipungsx/condemnedCOx360-Port-Switch) and [ds2-nx](https://github.com/VasilkovND/ds2-nx) by VasilkovND, with earlier work from [NFSMW-NX](https://github.com/StevensND/nfsmw-nx) by StevensND.
- **Recompilation and runtime** use [ReXGlue](https://github.com/rexglue/rexglue-sdk) by Tom Clay and contributors, including work from [Xenia](https://xenia.jp), and the [Switch SDK fork](https://github.com/nx-mod/rexglue-sdk-nx) by nx-mod.
- **Switch graphics and shaders** use [devkitPro](https://devkitpro.org/), [libnx](https://github.com/switchbrew/libnx), [deko3d](https://github.com/devkitPro/deko3d), [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) by hedge-dev and the uam integration from [SwitchWakerHD](https://github.com/centollOS/SwitchWakerHD).
- **CPU optimizations** adapt techniques from [ChanseyIsTheBest's Renut NX tools](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base/tree/172efc30b51b4504cd4f0ffca8dba616945d6997/tools). The port uses [SIMDe](https://github.com/simd-everywhere/simde) and ARM NEON for vector operations.
- **Media decoding and decompression** use [FFmpeg](https://ffmpeg.org/) and [libmspack](https://www.cabextract.org.uk/libmspack/).

## Licensing and legal

The port's source is licensed under [GPL-3.0](LICENSE). The [Switch SDK and its changes](https://github.com/nx-mod/rexglue-sdk-nx/blob/f961303/LICENSE) use BSD-3-Clause. The [XenosRecomp shader translator and its changes](shaders/LICENSE.md) use MIT. Other components retain their own licenses. See [third-party notices](THIRD_PARTY_NOTICES.md) for attributions and the LGPL library build notes.

The repository provides source, scripts and patches. Game code, assets and shaders remain the property of their respective rights holders. The source licenses do not grant rights to redistribute game content. Build locally from your own legally obtained discs. Please keep disc images, extracted files, generated game C++, game-derived NROs, shader dumps, libraries and caches out of public uploads and issue reports.

This unofficial fan project is independent of MachineGames, Bethesda Softworks, ZeniMax Media, Microsoft and Nintendo. All trademarks belong to their respective owners.

