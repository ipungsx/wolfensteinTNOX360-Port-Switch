# wtno-nx

Buy me a coffee, and support my next project,
Thanks

> https://ko-fi.com/ipungsx
> https://saweria.co/ipungsx


Wolfenstein: The New Order (Xbox 360) on the Nintendo Switch as a homebrew NRO. It's not an emulator: the game's
PowerPC code is statically recompiled to C++ with [ReXGlue](https://github.com/rexglue/rexglue-sdk) v0.10.0, and the
game is drawn with **Vulkan** through Mesa/NVK on Horizon, following
[F.E.A.R. NX](https://github.com/infriker/fear-nx): the ReXGlue snapshot it pins, its Mesa/NVK build for the Switch
([danfromtico/mesa-switch](https://github.com/danfromtico/mesa-switch)) and its app-owned Xenos Vulkan renderer
(`wtno/src/native`, from Project8 SW and nfsmw-nx). The game's own shaders are translated to SPIR-V at run time, so
there is no shader library to collect. The earlier deko3d version is kept on the
[`deko3d` branch](https://github.com/ipungsx/wolfensteinTNOX360-Port-Switch/tree/deko3d).

> [!NOTE]
> You need your own copy of the game (the retail Xbox 360 discs, all four). This repository contains no game data and
> no game code: the recompiled C++ is generated on your computer from your `default.xex`.

**Status: 0.5.0, experimental.** The Vulkan NRO boots, draws the title screen and menus, starts a new game, swaps to
Disc 2, relaunches into chapter 1 and reaches its first gameplay (the bomber over the Baltic Sea). Known issues: some
surfaces still show wrong materials (too reflective, mixed texture pages) and a few stretched polygons near the top of
the screen.

0.5.0 fixes the black screen after the chapter 1 cinematic. It was not the renderer: when a finished game thread was
destroyed from the main thread, the fiber code cleared the main thread's current fiber, and its next `SwitchToFiber`
faulted forever, freezing the game logic (`wtno/sdk-patches/0003`). The renderer now also draws the XDK 4x MSAA clear
views into the single-sample targets they alias (the depth buffer was never cleared before), and copies small resolves
back into guest memory, which the megatexture streaming reads on the CPU.
Installation guide (in Indonesian): [INSTALL.md](INSTALL.md).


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
follows (`XamLoaderLaunchTitle`) restarts the NRO with the game's launch data (`wtno/src/disco.cpp`,
`wtno/sdk-patches/0001`).


## What is specific to this game

| | |
|---|---|
| `setjmp` / `longjmp` | `0x830DA930` / `0x830D87B0`, replaced by the runtime's |
| XAPI fibers | id Tech 5 runs on fibers: `CreateFiber`, `SwitchToFiber`, `DeleteFiber`, `ConvertThreadToFiber`, `ConvertFiberToThread` go to the SDK's host fibers (`[entrypoint.rexcrt]` in the manifest) |
| Gap functions | 615 leaf functions without `.pdata` (`wtno/recomp/wtno_leaf_functions.toml`) |
| Disc swap and relaunch | `wtno/src/disco.cpp` and `wtno/sdk-patches/0001-disc-swap-relaunch-and-package-folder-hooks.patch` |
| Disc 1 install | Skipped: the two game data packages (`content_file_1.bin`, `content_file_2.bin`, version 4) are served read-only from the Disc 1 folder (`wtno/sdk-patches/0001`) |


## Layout

| Folder | Contents |
|---|---|
| `wtno/` | The game project: CMake, app and disc glue (`src/`), the Vulkan renderer (`src/native/`), codegen manifest (`recomp/`), scripts (`tools/`), patches to the SDK (`sdk-patches/`) |
| `patches/native-vulkan/` | F.E.A.R. NX's ReXGlue 0.10.0 snapshot (base `c94f5eb`) and its overlays |
| `patches/mesa-switch/` | F.E.A.R. NX's patches to Mesa/NVK for Horizon (base `d4a00ea`) |
| `toolchain/` | devkitA64 and libnx from their GitHub sources, for machines that cannot reach devkitpro.org |

## Build

On Linux (Ubuntu 24.04), without Docker. See [INSTALL.md](INSTALL.md). In short:

```
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 1).iso" -o game   # each of the 4 discs
wtno/tools/codegen.sh game/disc1/default.xex                                         # recompile it
bash wtno/tools/build_switch.sh       # Mesa/NVK, the SDK, then wtno/out/sw/wtno.nro
```

## Credits

The Vulkan version stands on F.E.A.R. NX (infriker) and what it credits: Project8 SW (R-drg), nfsmw-nx (StevensND),
mesa-switch (danfromtico, NaGaa95) and the Mesa/NVK/NAK contributors, ReXGlue (Tom Clay and contributors, built on
Xenia), devkitPro and switchbrew. The project layout and disc handling come from condemned-nx and ds2-nx (VasilkovND). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Legal

Unofficial fan port with no affiliation to Bethesda Softworks, MachineGames or ZeniMax Media. "Wolfenstein" is a
trademark of its owner. You provide your own legally obtained copy of the game. No prebuilt files are distributed: the
NRO contains code recompiled from the game, so it is made on your own computer from your copy. Running homebrew
requires custom firmware, which violates Nintendo's terms and can get a console banned.

Source code is under the GPL-3.0 license (see [LICENSE](LICENSE)), as F.E.A.R. NX and ds2-nx. The SDK changes are
under the SDK's BSD-3-Clause license, and Mesa under its MIT license.
