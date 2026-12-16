# wtno-nx Installation Guide (WIP)

This guide explains how to build and install **Wolfenstein: The New Order** (Xbox 360) on the Nintendo Switch as a
homebrew `.nro`.

This repository contains only source code, scripts, and patches. No game files or prebuilt binaries are distributed.
The executable, recompiled code, and shader library are built on your own computer from **your own retail discs**.
The NRO contains code translated from the game, and the shader library stores original game shaders. Both are derived
from the game and must not be redistributed.

Build order:

1. Extract all four discs.
2. Recompile `default.xex` to C++.
3. Set up the Switch toolchain and build the NRO.
4. Run the NRO on the console to dump game shaders.
5. Build the shader library on your computer.
6. Copy everything to the SD card.

## Requirements

| Requirement | Details |
|---|---|
| Nintendo Switch | Atmosphère and Homebrew Menu |
| microSD card | ~18 GB free space, exFAT recommended (largest file is 3.2 GB) |
| Disc images | Retail Xbox 360 Wolfenstein: The New Order, all four discs as `.iso` (XGD3) |
| Computer | Linux, ~20 GB free space, `clang` 19 or newer, `cmake`, `ninja`, `python3`, `git` |
| Shader library tools | `dxc` (DirectX Shader Compiler) and `spirv-val` |

All four discs carry the same `default.xex` code. Hashes used during development:

| Disc | `default.xex` SHA-256 |
|---|---|
| 1 | `40b5b8d29214f1b93aec28c99030404c9571e1ac1db56a47aebebc31eff91151` |
| 2 | `21d38c900496a7ab48e1b2e38e0de466f78d7c7cda449779e7c8f72ef88fa785` |
| 3 | `e940173316b674d6a53a82c4ea99207a3635671ec6acb6bd435c3edd82018121` |
| 4 | `e4cde1e72a51c6e1c277a2454fc9a7e10160fe446a16277475a03ba95848f743` |

Clone the repository with its submodules:

```
git clone --recursive https://github.com/ipungsx/wolfensteinTNOX360-Port-Switch.git wtno-nx
cd wtno-nx
```

## Step 1. Extract all four discs

```
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 1).iso" -o game
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 2).iso" -o game
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 3).iso" -o game
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 4).iso" -o game
```

Each disc goes into its own folder, `game/disc1` through `game/disc4`, according to its `dvdN.discid`. The
`$SystemUpdate` folder, `AvatarAssetPack`, and `nxeart` are skipped. The script can be stopped and resumed safely.

On Windows, `extract-xiso` (https://github.com/XboxDev/extract-xiso) works as well:
`extract-xiso.exe -x "<disc N>.iso" -d game\discN`.

**Do not merge the discs.** Identical filenames (`base/gameresources.resources`, `virtualtextures/_vmtr.pages`,
`c01p1.pages`, etc.) hold different data on each disc.

| Disc | Role |
|---|---|
| Disc 1 | Install disc: shared data (copied to HDD on Xbox 360; read directly from `disc1` in this port) |
| Disc 2 | Play disc, Chapters 1 to 4 |
| Disc 3 | Play disc, Chapters 5 to 11 |
| Disc 4 | Play disc, Chapters 12 to 16 |

## Step 2. Recompile the XEX

```
wtno/tools/codegen.sh game/disc1/default.xex
```

On first run, this script builds `rexglue` v0.10.0, then generates ~234 MB of C++ in `wtno/recomp/generated/default/`.
That folder is never committed to the repository. Output should finish cleanly with no `Unresolved` lines.

### Optional: icon from your disc

```
REX_DUMP_SECTIONS=dump wtno/out/host-sdk/out/linux-amd64/rexglue -f codegen wtno/recomp/wtno_manifest.toml
python3 wtno/tools/make_icon.py dump/image_82000000.bin
```

This extracts the Homebrew Menu icon from your `default.xex` title image into `wtno/assets/icon.jpg` (never committed).
Without this step, the NRO uses the neutral placeholder `wtno/res/icon.jpg`.

## Step 3. Switch toolchain and NRO

Install devkitPro: `sudo dkp-pacman -S switch-dev deko3d` (see https://devkitpro.org/wiki/Getting_Started).
If `devkitpro.org` is unreachable on your network, `toolchain/build_devkita64.sh` builds devkitA64 from GitHub sources
and `toolchain/build_libnx.sh` builds libnx, deko3d, and switch-tools.

```
wtno/tools/build_linux.sh
```

This applies the SDK patches in `wtno/sdk-patches/` in order and builds `wtno/out/sw/wtno.nro`.

## Step 4. Collect shaders on console

1. Set up the SD card as in Step 6, without the shader library files.
2. Launch any game while **holding R** to open Homebrew Menu in *title takeover* mode, then select
   **Wolfenstein: The New Order**. Do not launch from Album: applet mode does not have enough memory.
3. A black screen is expected while shaders are missing. Wait a few minutes, then exit with the HOME button.
4. Copy `sdmc:/switch/wtno-nx/shaders_dump/` to your computer.

## Step 5. Build the shader library

```
DXC=/path/to/dxc VAL=/path/to/spirv-val DKSH=1 shaders/build_library.sh <shaders_dump folder> shaders_out
```

This produces `shaders_out/wtno_shaders.dslib` and `shaders_out/shadercache_dksh.bin`. Any failed translations are
logged under `shaders_out/err/`.

## Step 6. SD card layout

```
sdmc:/switch/wtno-nx/
    wtno-nx.nro              wtno/out/sw/wtno.nro, renamed
    wtno_shaders.dslib       from Step 5
    shadercache_dksh.bin     from Step 5
    game/
        disc1/   default.xex  dvd1.discid  base/  virtualtextures/
        disc2/   default.xex  dvd2.discid  base/  virtualtextures/
        disc3/   default.xex  dvd3.discid  base/  virtualtextures/
        disc4/   default.xex  dvd4.discid  base/  virtualtextures/
```

`disc1` through `disc4` can also sit directly next to the NRO (without a `game/` folder).

Files written by the port at runtime:

| File | Purpose |
|---|---|
| `wtno_disco.txt` | Currently "inserted" disc. Delete to start again from Disc 1 |
| `wtno_relanzar.bin` | Temporary relaunch payload across disc swaps. Deleted automatically |
| `game/disc1/version.txt` | 4-byte marker telling the game Disc 1 shared data is installed |
| `wtno/` | Profile and save data |

## Disc 1 install and disc swapping

On Xbox 360, the game copies Disc 1's shared data (~6.5 GB) into two HDD packages (`INSTALLED_DATA_1` and
`INSTALLED_DATA_2`). This port **skips the copy**: both packages are served read-only directly from `game/disc1`, and
`game/disc1/version.txt` (version 4) marks the install as complete. Keep `disc1` on the SD card.

When a chapter transition requests another disc, the port switches the mounted disc folder without a dialog and reports
completion to the game. The game then relaunches itself: on Switch, the NRO writes `wtno_relanzar.bin` and exits
cleanly. **Launch wtno-nx again** to continue on the requested disc ("DISC N - CONTINUING" appears for a few seconds).
`[disco]` and `XamSwapDisc` log lines trace the flow.

## Graphics options menu

Press **ZL + ZR + Minus** in-game. Choices are saved to `wtno_opciones.toml`. Advanced settings go in `wtno.toml` next
to the NRO (`key = value`).

## Logs and diagnostics

Logs are written to `sdmc:/switch/wtno-nx/logs/`. When reporting an issue, include the logs and a brief note on where
and when it happened.

With `switch_atajos_depuracion = true` in `wtno.toml`, **ZL + ZR + Left** dumps a full frame and **ZL + ZR + Down**
saves a screenshot to `capturas/`.

## Troubleshooting

| Symptom | Action |
|---|---|
| `Not an Xbox 360 disc image` | Image is not XGD3/XISO or is corrupted |
| `no default.xex or dvdN.discid` | Image is not a Wolfenstein: The New Order disc |
| `default.xex sha256 ... is not the retail one` | Different disc revision; re-run Step 2 with your XEX |
| `devkitA64 not found` / `deko3d not installed` | Step 3 toolchain setup is incomplete |
| `sdk/ has changes that are not this patch series` | Reset the submodule (`git -C sdk checkout -- .`) and re-run Step 3 |
| `wtno: no game found` | `game/disc1` .. `game/disc4` folders are missing next to the NRO |
| `the game asks for disc N, which is not in game/discN` | That disc folder has not been copied |
| Exits cleanly after a disc swap | Expected: launch wtno-nx again to continue on the new disc |
| Black screen after Step 6 | `wtno_shaders.dslib` and `shadercache_dksh.bin` are missing next to the NRO |
