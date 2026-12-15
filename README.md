# wtno-nx

Buy me a coffee, and support my next project,
Thanks

> https://ko-fi.com/ipungsx
> https://saweria.co/ipungsx


Wolfenstein: The New Order (Xbox 360) on the Nintendo Switch as a homebrew NRO, following the structure of
[condemned-nx](https://github.com/ipungsx/condemnedCOx360-Port-Switch) and [ds2-nx](https://github.com/VasilkovND/ds2-nx).
It's not an emulator: the game's PowerPC code is statically recompiled to C++ with
[ReXGlue](https://github.com/rexglue/rexglue-sdk) v0.10.0 and built for the Switch on
[rexglue-sdk-nx](https://github.com/nx-mod/rexglue-sdk-nx) with a deko3d renderer.

> [!NOTE]
> You need your own copy of the game (the retail Xbox 360 discs, all four). This repository contains no game data and
> no game code: the recompiled C++ is generated on your computer from your `default.xex`.

**Status: 0.3.8, experimental.** The recompilation is clean (no unresolved branches). On a desktop build of the
same code (Linux, software Vulkan) the game boots, plays its intro, reaches the main menu, starts a new game, swaps
to Disc 2, and enters Chapter 1 gameplay on the bomber over the Baltic Sea. All 402 game shaders compile cleanly
through the deko3d pipeline (`wtno_shaders.dslib` + 2541 DKSH variants in `shadercache_dksh.bin`), with fixes for
cross-thread `Fiber::Destroy`, 4x MSAA fast clears, and megatexture readback ring sizing. Installation guide (in Indonesian):
[INSTALL.md](INSTALL.md).


## The four discs

| Disc | Role | Content |
|---|---|---|
| Disc 1 | Install disc | The shared data (`gameresources.resources`, `streamed.resources`, `_vmtr.pages`), copied by the game into game data packages |
| Disc 2 | Play disc | Chapters 1 to 4 |
| Disc 3 | Play disc | Chapters 5 to 11 |
| Disc 4 | Play disc | Chapters 12 to 16 |

The four `default.xex` hold the same code (only their encryption and media ID differ), so one recompiled program
serves all four. Each disc stays in its own folder (`game/disc1` ... `game/disc4`): the same names hold different data
on each disc. A disc swap (`XamSwapDisc`) moves `game:\` and `d:\` to the requested folder, and the relaunch that
follows (`XamLoaderLaunchTitle`) restarts the NRO with the game's launch data (`wtno/src/wtno_disco.cpp`,
`wtno/sdk-patches/0025`).


## What is specific to this game

| | |
|---|---|
| `setjmp` / `longjmp` | `0x830DA930` / `0x830D87B0`, replaced by the runtime's |
| XAPI fibers | id Tech 5 runs on fibers: `CreateFiber`, `SwitchToFiber`, `DeleteFiber`, `ConvertThreadToFiber`, `ConvertFiberToThread` go to the SDK's host fibers (`[entrypoint.rexcrt]` in the manifest) |
| Gap functions | 615 leaf functions without `.pdata` (`wtno/recomp/wtno_leaf_functions.toml`) |
| Disc swap and relaunch | `wtno/src/wtno_disco.cpp` and `wtno/sdk-patches/0025-disc-swap-and-relaunch-hooks.patch` |
| Disc 1 install | Skipped: the two game data packages (`content_file_1.bin`, `content_file_2.bin`, version 4) are served read-only from the Disc 1 folder (`wtno/sdk-patches/0026`) |
| Shader collection | `D3DDevice_CreateVertexShader` `0x82E7F2E8` and `D3DDevice_CreatePixelShader` `0x82E7F100` (`wtno/src/wtno_shader_dump.cpp`) |


## Layout

| Folder | Contents |
|---|---|
| `wtno/` | The game project: CMake, Switch glue (`src/`), codegen manifest (`recomp/`), scripts (`tools/`), SDK patches |
| `shaders/` | Shader toolchain from ds2-nx: Xenos microcode -> HLSL -> SPIR-V -> shader library and DKSH cache |
| `sdk/` | **Submodule** -> `rexglue-sdk-nx` (`switch` branch, pinned at `f961303`) |
| `toolchain/` | devkitA64, libnx and deko3d from their GitHub sources, for machines that cannot reach devkitpro.org |
| `tools/switch/cmake/` | `switch-devkitA64.cmake`, the CMake toolchain file |

## Build

See [INSTALL.md](INSTALL.md). In short:

```
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 1).iso" -o game   # each of the 4 discs
wtno/tools/codegen.sh game/disc1/default.xex                                         # recompile it
wtno/tools/build_linux.sh                                                            # -> wtno/out/sw/wtno.nro
```

## Credits

Everything here stands on condemned-nx, ds2-nx (VasilkovND) and the projects they credit: ReXGlue (Tom Clay and
contributors, built on Xenia), rexglue-sdk-nx (nx-mod), NFSMW-NX (StevensND), XenosRecomp (hedge-dev), SwitchWakerHD's
uam (centollOS), devkitPro and switchbrew, Atmosphère, FFmpeg. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Legal

Unofficial fan port with no affiliation to Bethesda Softworks, MachineGames or ZeniMax Media. "Wolfenstein" is a
trademark of its owner. You provide your own legally obtained copy of the game. No prebuilt files are distributed: the
NRO contains code recompiled from the game, so it is made on your own computer from your copy. Running homebrew
requires custom firmware, which violates Nintendo's terms and can get a console banned.

Source code is under the GPL-3.0 license (see [LICENSE](LICENSE)), as ds2-nx. The SDK changes are under the SDK's
BSD-3-Clause license, and the shader translator changes under MIT.
