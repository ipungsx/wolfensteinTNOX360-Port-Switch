// wtno - disc folders, disc swaps and relaunches (see cco_disco.h and sdk-patches/0025).

#include "cco_disco.h"

#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/kernel/xam/module.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#if defined(__SWITCH__)
#include <switch.h>
extern "C" char** __system_argv;
extern "C" int __system_argc;
#endif

namespace cco::disco {
namespace {

constexpr uint32_t kDiscos = 4;
constexpr uint32_t kMagia = 0x57544E4F;  // "WTNO"

std::mutex g_cerrojo;
std::filesystem::path g_programa;                    // folder of the NRO
std::array<std::filesystem::path, kDiscos + 1> g_carpeta;  // [1..4]: game/discN when it is there
uint32_t g_actual = 0;
bool g_dispositivos = false;

std::filesystem::path FicheroDisco() { return g_programa / "wtno_disco.txt"; }
std::filesystem::path FicheroRelanzar() { return g_programa / "wtno_relanzar.bin"; }

bool EsDisco(const std::filesystem::path& carpeta, uint32_t n) {
  std::error_code ec;
  return std::filesystem::is_regular_file(carpeta / "default.xex", ec) &&
         std::filesystem::is_regular_file(carpeta / ("dvd" + std::to_string(n) + ".discid"), ec);
}

std::string Dispositivo(uint32_t n) { return "\\Device\\WtnoDisc" + std::to_string(n); }

void GuardarActual(uint32_t n) {
  if (FILE* f = std::fopen(FicheroDisco().string().c_str(), "wb")) {
    std::fprintf(f, "%u\n", n);
    std::fclose(f);
  }
}

uint32_t LeerActual() {
  uint32_t n = 0;
  if (FILE* f = std::fopen(FicheroDisco().string().c_str(), "rb")) {
    if (std::fscanf(f, "%u", &n) != 1) n = 0;
    std::fclose(f);
  }
  return n;
}

}  // namespace

std::filesystem::path CarpetaInicial(const std::filesystem::path& carpeta_programa) {
  std::lock_guard lock(g_cerrojo);
  g_programa = carpeta_programa;
  const auto juego = carpeta_programa / "game";
  for (uint32_t n = 1; n <= kDiscos; ++n) {
    const auto c = juego / ("disc" + std::to_string(n));
    if (EsDisco(c, n)) g_carpeta[n] = c;
  }
  uint32_t n = LeerActual();
  if (n < 1 || n > kDiscos || g_carpeta[n].empty()) {
    n = 0;
    for (uint32_t i = 1; i <= kDiscos && !n; ++i) {
      if (!g_carpeta[i].empty()) n = i;
    }
  }
  if (n) {
    g_actual = n;
    return g_carpeta[n];
  }
  std::error_code ec;
  if (std::filesystem::is_regular_file(juego / "default.xex", ec)) return juego;  // one folder, no swaps
  return {};
}

uint32_t Actual() {
  std::lock_guard lock(g_cerrojo);
  return g_actual;
}

void Instalar() {
  std::lock_guard lock(g_cerrojo);
  auto* fs = REX_KERNEL_FS();
  std::string presentes;
  for (uint32_t n = 1; n <= kDiscos; ++n) {
    if (g_carpeta[n].empty()) continue;
    auto dev = std::make_unique<rex::filesystem::HostPathDevice>(Dispositivo(n), g_carpeta[n], true);
    if (dev->Initialize() && fs->RegisterDevice(std::move(dev))) {
      presentes += " " + std::to_string(n);
      g_dispositivos = true;
    } else {
      REXLOG_ERROR("[disco] could not mount {} as {}", g_carpeta[n].string(), Dispositivo(n));
      g_carpeta[n].clear();
    }
  }
  if (g_actual) {
    // game:\ and d:\ on the disc's own device from the start, so that every later swap is the same operation.
    fs->UnregisterSymbolicLink("game:");
    fs->UnregisterSymbolicLink("d:");
    fs->RegisterSymbolicLink("game:", Dispositivo(g_actual));
    fs->RegisterSymbolicLink("d:", Dispositivo(g_actual));
    GuardarActual(g_actual);
  }
  REXLOG_INFO("[disco] discs found:{}; in the tray: {}", presentes.empty() ? " none (single folder)" : presentes,
              g_actual);

  // A relaunch after a swap: its launch data back to XAM, once.
  const auto fichero = FicheroRelanzar();
  std::ifstream in(fichero, std::ios::binary);
  if (in) {
    uint32_t cab[3] = {};
    in.read(reinterpret_cast<char*>(cab), sizeof(cab));
    if (in && cab[0] == kMagia && cab[2] <= 1u << 20) {
      std::vector<uint8_t> datos(cab[2]);
      in.read(reinterpret_cast<char*>(datos.data()), datos.size());
      if (in || datos.empty()) {
        auto xam = REX_KERNEL_STATE()->GetKernelModule<rex::kernel::xam::XamModule>("xam.xex");
        auto& ld = xam->loader_data();
        ld.launch_data_present = !datos.empty();
        ld.launch_data = std::move(datos);
        REXLOG_INFO("[disco] relaunched on disc {} with {} bytes of launch data", cab[1], ld.launch_data.size());
      }
    } else {
      REXLOG_WARN("[disco] {} is not a relaunch record: ignored", fichero.string());
    }
    in.close();
    std::error_code ec;
    std::filesystem::remove(fichero, ec);
  }
}

}  // namespace cco::disco

// sdk-patches/0025: XamSwapDisc. The disc goes "in the tray": game:\ and d:\ move to its folder.
extern "C" bool rex_app_swap_disc(uint32_t disc_number) {
  using namespace cco::disco;
  std::lock_guard lock(g_cerrojo);
  if (disc_number < 1 || disc_number > kDiscos || g_carpeta[disc_number].empty() || !g_dispositivos) {
    REXLOG_ERROR("[disco] the game asks for disc {}, which is not in game/disc{}", disc_number, disc_number);
    return false;
  }
  if (disc_number != g_actual) {
    auto* fs = REX_KERNEL_FS();
    fs->UnregisterSymbolicLink("game:");
    fs->UnregisterSymbolicLink("d:");
    fs->RegisterSymbolicLink("game:", Dispositivo(disc_number));
    fs->RegisterSymbolicLink("d:", Dispositivo(disc_number));
    REXLOG_INFO("[disco] disc {} out, disc {} in ({})", g_actual, disc_number, g_carpeta[disc_number].string());
    g_actual = disc_number;
  }
  GuardarActual(g_actual);
  return true;
}

// sdk-patches/0025: XamLoaderLaunchTitle. The game restarts itself on the disc now in the tray (WTNO does so after a
// swap, with its map and save in the launch data): the NRO is started again by the homebrew loader with the same
// path, and cco_disco::Instalar hands the launch data back.
extern "C" void rex_app_relaunch(const char* launch_path, const uint8_t* launch_data, uint32_t launch_data_size) {
  using namespace cco::disco;
  {
    std::lock_guard lock(g_cerrojo);
    std::ofstream out(FicheroRelanzar(), std::ios::binary | std::ios::trunc);
    const uint32_t cab[3] = {kMagia, g_actual, launch_data ? launch_data_size : 0};
    out.write(reinterpret_cast<const char*>(cab), sizeof(cab));
    if (launch_data && launch_data_size) out.write(reinterpret_cast<const char*>(launch_data), launch_data_size);
    GuardarActual(g_actual);
  }
  REXLOG_INFO("[disco] the game relaunches {} on disc {} ({} bytes of launch data)", launch_path ? launch_path : "",
              cco::disco::Actual(), launch_data_size);
#if defined(__SWITCH__)
  if (envHasNextLoad() && __system_argc > 0 && __system_argv && __system_argv[0]) {
    static char argv[1024];
    std::snprintf(argv, sizeof(argv), "\"%s\"", __system_argv[0]);
    if (R_SUCCEEDED(envSetNextLoad(__system_argv[0], argv))) {
      REXLOG_INFO("[disco] restarting {}", __system_argv[0]);
      rex::FlushLogging();
      std::_Exit(0);
    }
  }
  REXLOG_ERROR("[disco] the homebrew loader cannot restart the program: start it again by hand (the swap is kept)");
  rex::FlushLogging();
#endif
}
