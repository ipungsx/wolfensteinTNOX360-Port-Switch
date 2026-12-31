# Third-party notices

The wtno-nx port uses [GPL-3.0](LICENSE). Components listed below retain their own licenses and copyright notices. The license files and source headers for each component contain the applicable terms.

## Port and runtime

- [condemned-nx](https://github.com/ipungsx/condemnedCOx360-Port-Switch) by ipungsx and [ds2-nx](https://github.com/VasilkovND/ds2-nx) by VasilkovND supplied the project structure, Switch integration, shader tools and earlier SDK patches (GPL-3.0). The earlier [NFSMW-NX](https://github.com/StevensND/nfsmw-nx) work by StevensND contributed to the renderer and shader tooling. The SDK and translator portions retain the licenses below.
- [ReXGlue v0.10.0](https://github.com/rexglue/rexglue-sdk/tree/c94f5ebdcb3c9d1a460ca48e04f9758448f8d518) generates the C++ sources on the build computer. [rexglue-sdk-nx](https://github.com/nx-mod/rexglue-sdk-nx/tree/f961303) by nx-mod provides the Switch runtime, Xbox 360 kernel support, GPU command processing and deko3d backend. The SDK and its modifications use [BSD-3-Clause](https://github.com/nx-mod/rexglue-sdk-nx/blob/f961303/LICENSE). Copyright © 2026 Tom Clay. Portions derived from [Xenia](https://xenia.jp) are copyright © 2022 Ben Vanik and Xenia project contributors.
- [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) translates Xenos shader microcode to HLSL. The translator and its modifications use the [MIT license](shaders/LICENSE.md). Copyright © 2025 hedge-dev and contributors.
- [Renut NX tools](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base/tree/172efc30b51b4504cd4f0ffca8dba616945d6997/tools) by ChanseyIsTheBest and contributors informed the generated-code optimizations in [guest_fastpaths.py](wtno/tools/guest_fastpaths.py) and [guest_workers.py](wtno/tools/guest_workers.py). See the [performance notes](wtno/PERFORMANCE.md) for the techniques adapted to this port.

## SDK, toolchain and shader dependencies

This list covers the SDK and build tools as well as runtime components. The exact set linked into a binary depends on the build configuration.

| Library | License |
|---|---|
| [FFmpeg](https://ffmpeg.org) (libavcodec, libavutil for the WMA Pro/XMA, WMA v2, MP3 and WMV3 decoders) | LGPL-2.1-or-later (configured without GPL parts) |
| [libmspack](https://www.cabextract.org.uk/libmspack/) by Stuart Caie (LZX decompression) | LGPL-2.1 |
| [fmt](https://github.com/fmtlib/fmt), [spdlog](https://github.com/gabime/spdlog) | MIT |
| [xxHash](https://github.com/Cyan4973/xxHash) | BSD-2-Clause |
| [SIMDe](https://github.com/simd-everywhere/simde) | MIT |
| [toml++](https://github.com/marzer/tomlplusplus) | MIT |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT |
| [o1heap](https://github.com/pavel-kirienko/o1heap) | MIT |
| [inja](https://github.com/pantor/inja) | MIT |
| [utfcpp](https://github.com/nemtrif/utfcpp) | BSL-1.0 |
| [CLI11](https://github.com/CLIUtils/CLI11) | BSD-3-Clause |
| AES-128 by LuoPeng (`sdk/thirdparty/aes_128`) | MIT |
| [deko3d](https://github.com/devkitPro/deko3d) (devkitPro's package) | zlib |
| [uam](https://github.com/devkitPro/uam), as vendored by [SwitchWakerHD](https://github.com/centollOS/SwitchWakerHD) (`runtime/third_party/uam`, with the patches its `PATCHES.md` lists) | zlib / MIT |
| [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) | Apache-2.0 |
| [libnx](https://github.com/switchbrew/libnx) and the devkitA64 runtime (newlib, libstdc++) | ISC for libnx, plus newlib and GCC runtime licenses |

## Host tools

[devkitPro](https://devkitpro.org/) provides the Switch cross-compilation tools. The [shader build](shaders/build_library.sh) runs Microsoft's [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) and [spirv-val](https://github.com/KhronosGroup/SPIRV-Tools) on the build computer. The [DKSH cache builder](shaders/dksh/CMakeLists.txt) uses SPIRV-Cross and uam. The optional ARM64 instruction tests use GCC, GNU binutils and [QEMU](https://www.qemu.org/).

## FFmpeg and libmspack

The SDK uses FFmpeg's libavcodec and libavutil for media decoding and libmspack for LZX decompression. The Switch build includes SDK-specific FFmpeg configuration and source changes. Refer to the pinned [SDK setup script](https://github.com/nx-mod/rexglue-sdk-nx/blob/f961303/tools/switch_setup.py), the SDK's `switch/overlay/` and the local `sdk/thirdparty/` sources for the revisions, notices and modifications.

To rebuild with modified libraries, prepare the SDK as described in [INSTALL.md](INSTALL.md), retain the matching generated game sources locally, apply your library changes in a separate working copy and rebuild the affected libraries and NRO with [build_linux.sh](wtno/tools/build_linux.sh). Keep the corresponding library sources, modifications and build instructions together.

## Game content and trademarks

The port's licenses do not cover the retail game, its assets or the shaders extracted from it. Use your own copy and keep game-derived builds and data private.

Wolfenstein, Nintendo Switch and Xbox 360 are trademarks of their respective owners. This independent project is unaffiliated with MachineGames, Bethesda Softworks, ZeniMax Media, Nintendo and Microsoft.
