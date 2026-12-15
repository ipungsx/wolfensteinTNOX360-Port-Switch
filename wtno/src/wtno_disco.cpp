// wtno - disc folders, disc swaps and relaunches (see wtno_disco.h and sdk-patches/0025).

#include "wtno_disco.h"

#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/kernel/xam/module.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xam/content_manager.h>
#include <rex/system/xam/user_profile.h>

#include <array>
#include <chrono>
#include <thread>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#if defined(__SWITCH__)
#include <switch.h>
#include <rex/ui/superposicion.h>
extern "C" u32 __nx_applet_exit_mode;
extern "C" NX_NORETURN void __libnx_exit(int rc);
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace wtno::disco {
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

// The game data the Xbox 360 copies from Disc 1 to the hard drive (id360GameData): every file of its install list
// (0x83206A74) is on Disc 1 under the same name, split first-fit into two packages of at most 0xF9C00000 bytes,
// content_file_1.bin and content_file_2.bin (saved-game content, type 1), each with a version.txt that must read
// 4 (big-endian). Instead of the copy (6.5 GB, hours of streaming install), both packages are served from the
// Disc 1 folder itself (sdk-patches/0026): version.txt is written there once, and an empty folder per package in
// the content storage is enough for the game to find them.
constexpr const char* kPaquetes[] = {"content_file_1.bin", "content_file_2.bin"};
bool g_preinstalado = false;

void PrepararDatosInstalados() {
  const auto& disco1 = g_carpeta[1];
  if (disco1.empty()) return;
  std::error_code ec;
  const auto version = disco1 / "version.txt";
  if (!std::filesystem::exists(version, ec)) {
    std::ofstream out(version, std::ios::binary);
    const uint8_t cuatro[4] = {0, 0, 0, 4};
    out.write(reinterpret_cast<const char*>(cuatro), 4);
    if (!out) {
      REXLOG_WARN("[disco] cannot write {}: the game will install Disc 1 itself", version.string());
      return;
    }
  }
  auto* ks = REX_KERNEL_STATE();
  auto* contenido = ks->content_manager();
  const uint64_t xuid = ks->user_profile() ? ks->user_profile()->xuid() : 0;
  // The game knows its packages by their display name, "Required Content N" (what it gives XamContentCreate when
  // it installs): a folder without that header is listed under its file name, and the game installs again (on the
  // console: the storage selector, a failed copy onto the read-only Disc 1, and a relaunch with
  // "+xen_deviceRemoved 1").
  for (int i = 0; i < 2; ++i) {
    rex::system::xam::XCONTENT_AGGREGATE_DATA datos;
    datos.device_id = 1;
    datos.content_type = rex::system::XContentType::kSavedGame;
    datos.title_id = ks->title_id();
    datos.xuid = xuid;
    datos.set_file_name(kPaquetes[i]);
    datos.set_display_name(rex::path_to_utf16("Required Content " + std::to_string(i + 1)));
    const auto carpeta = contenido->ResolvePackagePath(xuid, datos);
    std::filesystem::create_directories(carpeta, ec);
    contenido->WriteContentHeaderFile(xuid, datos);
  }
  g_preinstalado = true;
  REXLOG_INFO("[disco] Disc 1 game data served from {} (no install copy)", disco1.string());
}

}  // namespace

std::filesystem::path CarpetaInicial(const std::filesystem::path& carpeta_programa) {
  std::lock_guard lock(g_cerrojo);
  g_programa = carpeta_programa;
  // game/discN, or discN straight next to the NRO.
  const auto juego = carpeta_programa / "game";
  for (uint32_t n = 1; n <= kDiscos; ++n) {
    for (const auto& c : {juego / ("disc" + std::to_string(n)), carpeta_programa / ("disc" + std::to_string(n))}) {
      if (g_carpeta[n].empty() && EsDisco(c, n)) g_carpeta[n] = c;
    }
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
  // Nothing found: say where it was looked for (the SDK only reports a missing game_data_root).
  std::string vistos;
  for (uint32_t i = 1; i <= kDiscos; ++i) {
    for (const auto& c : {juego / ("disc" + std::to_string(i)), carpeta_programa / ("disc" + std::to_string(i))}) {
      vistos += "\n  " + c.string() + (std::filesystem::is_directory(c, ec) ? " (folder there, but no default.xex + dvd" +
                                          std::to_string(i) + ".discid inside)" : " (no folder)");
    }
  }
  REXLOG_ERROR("wtno: no disc found. Looked for:{}", vistos);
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
  PrepararDatosInstalados();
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
#if defined(__SWITCH__)
        // Over the game's first frames: where it goes on (the overlay of the options menu, upper case only).
        std::thread([disco = cab[1]] {
          rex::ui::FijarSuperposicion({"\x02" "WOLFENSTEIN: THE NEW ORDER", "",
                                       "DISC " + std::to_string(disco) + " - CONTINUING"});
          std::this_thread::sleep_for(std::chrono::seconds(15));
          rex::ui::FijarSuperposicion({});
        }).detach();
#endif
      }
    } else {
      REXLOG_WARN("[disco] {} is not a relaunch record: ignored", fichero.string());
    }
    in.close();
    std::error_code ec;
    std::filesystem::remove(fichero, ec);
  }
}

}  // namespace wtno::disco

// sdk-patches/0025: XamSwapDisc. The disc goes "in the tray": game:\ and d:\ move to its folder.
extern "C" bool rex_app_swap_disc(uint32_t disc_number) {
  using namespace wtno::disco;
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
// path, and wtno_disco::Instalar hands the launch data back.
extern "C" void rex_app_relaunch(const char* launch_path, const uint8_t* launch_data, uint32_t launch_data_size) {
  using namespace wtno::disco;
  {
    std::lock_guard lock(g_cerrojo);
    std::ofstream out(FicheroRelanzar(), std::ios::binary | std::ios::trunc);
    const uint32_t cab[3] = {kMagia, g_actual, launch_data ? launch_data_size : 0};
    out.write(reinterpret_cast<const char*>(cab), sizeof(cab));
    if (launch_data && launch_data_size) out.write(reinterpret_cast<const char*>(launch_data), launch_data_size);
    GuardarActual(g_actual);
  }
  REXLOG_INFO("[disco] the game relaunches {} on disc {} ({} bytes of launch data)", launch_path ? launch_path : "",
              wtno::disco::Actual(), launch_data_size);
#if defined(__SWITCH__)
  // A restart through the homebrew loader (envSetNextLoad + exit to hbloader) crashes here: the guest, GPU and audio
  // threads outlive the NRO and the next one is loaded into the same process (see the SDK's ExitProcess). So the
  // relaunch is kept in wtno_relanzar.bin and the process ends the clean way (applet exit mode, as the SDK's HOME
  // exit), without an error dialog. Started again, wtno-nx goes on with the disc and the launch data of the record,
  // and says so over the game for a few seconds (Instalar).
  REXLOG_INFO("[disco] relaunch saved; ending the process (start wtno-nx again to continue)");
  rex::FlushLogging();
  std::fflush(nullptr);
  __nx_applet_exit_mode = 1;
  __libnx_exit(0);
#elif defined(__linux__)
  // Desktop: the same restart, in place.
  static char exe[4096];
  const ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
  if (n > 0) {
    exe[n] = 0;
    std::vector<std::string> args;
    if (std::ifstream cmd("/proc/self/cmdline", std::ios::binary); cmd) {
      for (std::string a; std::getline(cmd, a, '\0');) args.push_back(a);
    }
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    REXLOG_INFO("[disco] restarting {}", exe);
    rex::FlushLogging();
    execv(exe, argv.data());
  }
#endif
}

// sdk-patches/0026: the installed game data packages are the Disc 1 folder, read-only.
extern "C" void rex_app_package_folder(const char* file_name, uint32_t content_type, std::filesystem::path* folder,
                                       bool* read_only) {
  using namespace wtno::disco;
  if (!g_preinstalado || content_type != 1 || !file_name) return;
  for (const char* nombre : kPaquetes) {
    if (std::strcmp(file_name, nombre) == 0) {
      *folder = g_carpeta[1];
      *read_only = true;
      return;
    }
  }
}
