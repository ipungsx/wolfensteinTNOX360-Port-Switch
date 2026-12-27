// wtno - Wolfenstein: The New Order (Xbox 360) on the Nintendo Switch.
//
// Based on ds2-nx's deadspace2/src/ds2_app.h (itself from halo3-nx).
//
// Where the game is, next to the NRO (sdmc:/switch/wtno-nx/ on the console): game/disc1 ... game/disc4, each disc
// extracted whole. Disc 1 installs the shared data, Discs 2 to 4 are played; swaps and relaunches are in wtno_disco.
// The four default.xex carry the same code (Title ID 425307F5, version 0.0.0.1), recompiled once.

#pragma once

#include "wtno_menu.h"
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/system.h>
#include <rex/ui/overlay/achievement_notification.h>

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>

#include "wtno_cpu.h"
#include "wtno_disco.h"
#if WTNO_DEKO3D
#include "wtno_gpu.h"
#endif

#if defined(__SWITCH__)
#include <rex/ui/switch_apm.h>
#endif

// Handheld GPU clock through Horizon's own performance profiles (not an overclock), as ds2-nx and ds3-nx do.
REXCVAR_DEFINE_INT32(wtno_gpu_portatil_mhz, 460, "WTNO",
                     "GPU in handheld mode through Horizon's performance profiles: 460 or 384 MHz; 0 = leave it "
                     "(307.2 MHz stock)")
    .range(0, 460);

REXCVAR_DEFINE_STRING(wtno_game_dir, "", "WTNO", "Extracted disc folder. Empty: game/ next to the executable.");

class WtnoApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<WtnoApp>(new WtnoApp(ctx, "wtno", PPCImageConfig));
  }

 protected:
#if WTNO_DEKO3D
  // No Xenos emulation plugin in the deko3d build: wtno_gpu.cpp answers the game's Direct3D and reads its ring.
  void OnPreSetup(rex::RuntimeConfig& config) override {
    if (!config.graphics) config.graphics = wtno::gpu::CreateGraphicsSystem();
  }
#endif

  // game_data_root is the folder with default.xex: game/ next to the NRO (or wtno_game_dir).
  void OnConfigurePaths(rex::PathConfig& paths) override {
    if (!paths.game_data_root.empty()) return;
    std::error_code ec;
    if (const std::string flag = REXCVAR_GET(wtno_game_dir); !flag.empty()) {
      paths.game_data_root = flag;
      return;
    }
    const auto folder = rex::filesystem::GetExecutableFolder();
    if (folder.empty()) return;
    // game/disc1..disc4 (the disc in wtno_disco.txt first), or one disc extracted straight into game/.
    if (auto disco = wtno::disco::CarpetaInicial(folder); !disco.empty()) paths.game_data_root = disco;
  }

  void OnPostInitLogging() override {
    wtno::cpu::InformarSistema();
    wtno::menu::CargarOpciones();  // the options menu's saved choices, over wtno.toml (before the cvars are final)
    DefaultFlag("input_vibracion", "true");
    DefaultFlag("input_vibracion_fuerza", "0.5");
#if WTNO_DEKO3D
    // Only the 160x128 (20480 texels) VT feedback resolve is read back by the CPU; smaller bloom/cube resolves stay on GPU.
    DefaultFlag("nfsmw_nativo_leer_resueltas_min_texels", "20480");
    DefaultFlag("nfsmw_nativo_leer_resueltas_texels", "20480");
    // Linear VT physical caches use 2D dirty-tile hashing in texturas.cpp; tiled static textures keep sampled hashing.
    DefaultFlag("nfsmw_nativo_huellas_kb_fotograma", "4096");
    // Keep Switch RAM headroom for multi-level guest physical allocations (avoids 0x0000CE01 OOM hangs).
    DefaultFlag("nfsmw_dk_subida_mb", "24");
    DefaultFlag("nfsmw_dk_geometria_mb", "48");
    DefaultFlag("nfsmw_nativo_texturas_mb_max", "160");
    DefaultFlag("nfsmw_io_rangos_mb", "24");
    // id Tech 5 MegaTexture pages are 64 KB; default 256 KB floor skipped 100% of VT reads (0% cache hit, 37% re-reads).
    DefaultFlag("nfsmw_io_rangos_min_kb", "64");
    // Pipeline GPU earlier on 160-230 draw frames (cuts 5-10 ms/frame GPU idle gap) and halve static mesh hashing.
    DefaultFlag("nfsmw_dk_envio_parcial", "80");
    DefaultFlag("nfsmw_dk_geometria_confianza", "2");
    DefaultFlag("audio_switch_tramas_en_cola", "16");
#else
    DefaultFlag("gpu_plugin", "xenos");
    DefaultFlag("gpu_allow_invalid_fetch_constants", "true");
#if defined(__SWITCH__)
    // Mesa NVK on Switch: force native NWindow FIFO present mode, FSI render target path (id Tech 5 EDRAM aliasing
    // renders black on FBO; Mesa NVK GM20B supports VK_EXT_fragment_shader_interlock), fast readback_resolve for VT
    // feedback, single pipeline compiler thread, and bounded texture cache within the 3.1 GB Horizon app RAM budget.
    DefaultFlag("vulkan_allow_present_mode_immediate", "false");
    DefaultFlag("vulkan_allow_present_mode_mailbox", "false");
    DefaultFlag("vulkan_dynamic_rendering", "false");
    DefaultFlag("render_target_path_vulkan", "fsi");
    DefaultFlag("readback_resolve", "fast");
    DefaultFlag("async_shader_compilation", "false");
    DefaultFlag("vulkan_async_skip_incomplete_frames", "false");
    DefaultFlag("vulkan_pipeline_creation_threads", "1");
    DefaultFlag("texture_cache_memory_limit_soft", "128");
    DefaultFlag("texture_cache_memory_limit_hard", "192");
    DefaultFlag("audio_switch_tramas_en_cola", "16");
#endif
#endif
  }

  void OnLoadXexImage(std::string& xex_image) override {
    std::error_code ec;
    const auto root = game_data_root();
    if (root.empty()) {
      Fail("wtno: no game found: extract each disc into game/disc1 ... game/disc4 next to the NRO");
    }
    for (const char* f : {"base/gameresources.index", "base/gameresources.resources", "base/streamed.resources",
                          "virtualtextures/_vmtr.pages"}) {
      if (!std::filesystem::exists(root / f, ec)) {
        Fail(std::string("wtno: ") + f + " is missing from " + root.string() +
             " (copy the whole extracted disc into its folder)");
      }
    }
    REXLOG_INFO("wtno: disc {} at {}; loading {}", wtno::disco::Actual(), root.string(), xex_image);
  }

  void OnPreLaunchModule() override {
    wtno::disco::Instalar();
    wtno::cpu::Configurar();
    wtno::menu::Instalar();
#if defined(__SWITCH__)
    if (const int32_t mhz = REXCVAR_GET(wtno_gpu_portatil_mhz); mhz > 0) {
      RexSwitchApmPedirGpuMhz(mhz);
      RexSwitchApmAplicar();
    }
#endif
  }

  // No achievement toast: on the Switch it moves presentation to the UI thread (ds2-nx, ds3-nx).
  std::unique_ptr<rex::ui::AchievementNotificationDialog> CreateAchievementNotificationDialog() override {
    return nullptr;
  }

 private:
  static void DefaultFlag(const char* name, const char* value) {
    if (!rex::cvar::GetFlagInfo(name) || rex::cvar::GetFlagSource(name) != rex::cvar::Source::kDefault) return;
    rex::cvar::SetFlagByName(name, value);
  }

  [[noreturn]] static void Fail(const std::string& msg) {
    REXLOG_ERROR("{}", msg);
    rex::ShowSimpleMessageBox(rex::SimpleMessageBoxType::Error, msg);
    rex::FlushLogging();
    std::_Exit(1);
  }
};
