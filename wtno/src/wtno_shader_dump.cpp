// wtno - collects the game's shaders as it creates them, for the shader library.
//
// Why: the deko3d renderer draws with shaders translated ahead of time (XenosRecomp -> HLSL -> SPIR-V), found
// by a fingerprint of each shader's container. WTNO keeps its shaders inside id Tech 5's
// resource files (gameresources.resources), not as raw containers on the disc. Every shader, however, goes through the XDK's
// D3DDevice_CreateVertexShader / D3DDevice_CreatePixelShader with its container already decompressed in
// guest memory (r3 = pFunction). Wrapping those two functions catches every shader the game really uses,
// whatever its archive format, and the container is exactly what XenosRecomp reads.
//
// Each new container is written once to <NRO folder>/shaders_dump/{vs,ps}_<xxh3>.bin (XXH3_64bits of the
// whole container, the key XenosRecomp itself uses). Copy that folder back to the PC to build the library.
// Off by default now that the set is collected (writing ~1,300 files to the SD card froze the first load for
// ~40 s); turn it on with --wtno_shader_dump=true to collect shaders again. Containers the library does not have
// are always written: copy them into the dump on the PC and rebuild the library.
//
// The same two hooks feed the shader library (wtno_shaders.h): before the call, which library entry the container
// is; after it, where the new object keeps its microcode, so the ring can tell which shader an IM_LOAD is.
//
// Container layout (XenosRecomp's ShaderContainer, big-endian): flags (0x102A11xx), virtualSize,
// physicalSize, ...; the container is virtualSize + physicalSize bytes.

#include "wtno_pch.h"

#include "wtno_shaders.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include <xxhash.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

REXCVAR_DEFINE_BOOL(wtno_shader_dump, false, "WTNO",
                    "Write every shader container the game creates to shaders_dump/ next to the executable.");

namespace {

struct CachedContainer {
  const char* stage;
  uint32_t flags;
  bool missing;
  std::vector<uint8_t> data;
};

std::mutex g_mutex;
std::unordered_map<uint64_t, CachedContainer> g_cached;
std::unordered_set<uint64_t> g_written_hashes;
std::filesystem::path g_dir;
std::atomic<uint32_t> g_written{0};
std::atomic<uint32_t> g_rejected{0};
std::atomic<bool> g_dump_requested{false};

bool WriteContainerLocked(uint64_t hash, const CachedContainer& entry) {
  if (!g_written_hashes.insert(hash).second) return false;
  if (g_dir.empty()) {
    g_dir = rex::filesystem::GetExecutableFolder() / "shaders_dump";
    std::error_code ec;
    std::filesystem::create_directories(g_dir, ec);
  }
  char name[64];
  std::snprintf(name, sizeof(name), "%s_%016llx.bin", entry.stage, static_cast<unsigned long long>(hash));
  const auto path = g_dir / name;
  std::error_code ec;
  if (std::filesystem::exists(path, ec)) return false;  // from an earlier run
  if (FILE* f = std::fopen(path.string().c_str(), "wb")) {
    std::fwrite(entry.data.data(), 1, entry.data.size(), f);
    std::fclose(f);
    const uint32_t n = g_written.fetch_add(1) + 1;
    if (entry.missing && wtno::shaders::Global().cargada()) {
      REXLOG_WARN("[shaders] {} not in the library: written to shaders_dump/{} ({} bytes)", entry.stage, name,
                  entry.data.size());
    } else if (n <= 4 || n % 100 == 0) {
      REXLOG_INFO("[shaders] {} new containers written (last: {} {} bytes, flags {:08X})", n, name,
                  entry.data.size(), entry.flags);
    }
    return true;
  }
  return false;
}

void RecordContainer(uint8_t* base, uint32_t address, const char* stage, bool missing) {
  if (!address || !REXCVAR_GET(wtno_shader_dump)) return;
  const uint32_t flags = REX_LOAD_U32(address);
  const uint32_t virtual_size = REX_LOAD_U32(address + 4);
  const uint32_t physical_size = REX_LOAD_U32(address + 8);
  const uint64_t size = uint64_t(virtual_size) + physical_size;
  if ((flags & 0xFFFF0000u) != 0x102A0000u || size < 36 || size > (4u << 20)) {
    if (g_rejected.fetch_add(1) < 8) {
      REXLOG_WARN("[shaders] {} at {:08X}: not a shader container (flags {:08X}, size {})", stage, address,
                  flags, size);
    }
    return;
  }
  const uint8_t* data = REX_RAW_ADDR(address);
  const uint64_t hash = XXH3_64bits(data, size);

  std::lock_guard<std::mutex> lock(g_mutex);
  auto [it, inserted] = g_cached.try_emplace(hash);
  if (inserted) {
    it->second.stage = stage;
    it->second.flags = flags;
    it->second.missing = missing;
    it->second.data.assign(data, data + size);
  }
  if (REXCVAR_GET(wtno_shader_dump)) {
    WriteContainerLocked(hash, it->second);
  }
}

// The library entry of the container at `address` (r3 before the call), or nullptr.
const rex::x360::EntradaShader* Entrada(uint8_t* base, uint32_t address) {
  auto& biblioteca = wtno::shaders::Global();
  if (!address || !biblioteca.cargada()) return nullptr;
  const uint32_t flags = REX_LOAD_U32(address);
  const uint64_t size = uint64_t(REX_LOAD_U32(address + 4)) + REX_LOAD_U32(address + 8);
  if ((flags & 0xFFFF0000u) != 0x102A0000u || size < 36 || size > (4u << 20)) return nullptr;
  return biblioteca.PorContenedor({REX_RAW_ADDR(address), size_t(size)});
}

// After the call r3 is the new object.
void Registrar(PPCContext& ctx, uint32_t container, const rex::x360::EntradaShader* entrada) {
  auto& biblioteca = wtno::shaders::Global();
  if (container && biblioteca.cargada()) {
    biblioteca.RegistrarObjeto(rex::system::kernel_memory(), ctx.r3.u32, entrada);
  }
}

}  // namespace

namespace wtno::shaders {

void RequestDump() { g_dump_requested.store(true, std::memory_order_release); }

bool ConsumeDumpRequest() { return g_dump_requested.exchange(false, std::memory_order_acq_rel); }

uint32_t DumpCachedContainers() {
  std::lock_guard<std::mutex> lock(g_mutex);
  uint32_t newly_written = 0;
  for (const auto& [hash, entry] : g_cached) {
    if (WriteContainerLocked(hash, entry)) ++newly_written;
  }
  REXLOG_INFO("[shaders] on-demand dump: {} new containers written ({} cached) to shaders_dump/", newly_written,
              g_cached.size());
  rex::FlushLogging();
  return newly_written;
}

uint32_t CachedContainerCount() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return uint32_t(g_cached.size());
}

}  // namespace wtno::shaders

// D3DDevice_CreateVertexShader (XDK 2.0.21250, 2014): 0x82E7F2E8. Found by its shape: reads the container's flags,
// virtualSize and physicalSize from r3, allocates an 872-byte header plus the virtual part (lis r4,0x2480), copies
// the virtual part, then allocates the physical part (lis r4,0xB580) and copies the microcode into it. Called from
// the renderer at 0x827FDDB0 with the result stored at +588.
REX_EXTERN(__imp__sub_82E7F2E8);
REX_EXTERN(sub_82E7F2E8) {
  const uint32_t container = ctx.r3.u32;
  const rex::x360::EntradaShader* entrada = Entrada(base, container);
  RecordContainer(base, container, "vs", !entrada);
  __imp__sub_82E7F2E8(ctx, base);
  Registrar(ctx, container, entrada);
}

// D3DDevice_CreatePixelShader: 0x82E7F100, the same shape with a 40-byte header. Called from 0x827FE48C and
// 0x827FE7CC with the result stored at +628.
REX_EXTERN(__imp__sub_82E7F100);
REX_EXTERN(sub_82E7F100) {
  const uint32_t container = ctx.r3.u32;
  const rex::x360::EntradaShader* entrada = Entrada(base, container);
  RecordContainer(base, container, "ps", !entrada);
  __imp__sub_82E7F100(ctx, base);
  Registrar(ctx, container, entrada);
}
