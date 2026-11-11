// wtno - Wolfenstein: The New Order (Xbox 360) on the Nintendo Switch.
//
// Based on ds2-nx's deadspace2/src/ds2_app.h (itself from halo3-nx).
//
// Where the game is, next to the NRO (sdmc:/switch/wtno-nx/ on the console): game/disc1 ... game/disc4, each disc
// extracted whole. Disc 1 installs the shared data, Discs 2 to 4 are played; swaps and relaunches are in cco_disco.
// The four default.xex carry the same code (Title ID 425307F5, version 0.0.0.1), recompiled once.

#pragma once

#include "cco_menu.h"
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

#include "cco_cpu.h"
#include "cco_disco.h"
#if CCO_DEKO3D
#include "cco_gpu.h"
#endif

#if defined(__SWITCH__)
#include <rex/ui/switch_apm.h>
#endif

// Handheld GPU clock through Horizon's own performance profiles (not an overclock), as ds2-nx and ds3-nx do.
REXCVAR_DEFINE_INT32(cco_gpu_portatil_mhz, 460, "CCO",
                     "GPU in handheld mode through Horizon's performance profiles: 460 or 384 MHz; 0 = leave it "
                     "(307.2 MHz stock)")
    .range(0, 460);

REXCVAR_DEFINE_STRING(cco_game_dir, "", "CCO", "Extracted disc folder. Empty: game/ next to the executable.");

class CcoApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<CcoApp>(new CcoApp(ctx, "wtno", PPCImageConfig));
  }

 protected:
#if CCO_DEKO3D
  // No Xenos emulation plugin in the deko3d build: cco_gpu.cpp answers the game's Direct3D and reads its ring.
  void OnPreSetup(rex::RuntimeConfig& config) override {
    if (!config.graphics) config.graphics = cco::gpu::CreateGraphicsSystem();
  }
#endif

  // game_data_root is the folder with default.xex: game/ next to the NRO (or cco_game_dir).
  void OnConfigurePaths(rex::PathConfig& paths) override {
    if (!paths.game_data_root.empty()) return;
    std::error_code ec;
    if (const std::string flag = REXCVAR_GET(cco_game_dir); !flag.empty()) {
      paths.game_data_root = flag;
      return;
    }
    const auto folder = rex::filesystem::GetExecutableFolder();
    if (folder.empty()) return;
    // game/disc1..disc4 (the disc in wtno_disco.txt first), or one disc extracted straight into game/.
    if (auto disco = cco::disco::CarpetaInicial(folder); !disco.empty()) paths.game_data_root = disco;
  }

  void OnPostInitLogging() override {
    cco::cpu::InformarSistema();
    cco::menu::CargarOpciones();  // the options menu's saved choices, over cco.toml (before the cvars are final)
    DefaultFlag("input_vibracion", "true");
    DefaultFlag("input_vibracion_fuerza", "0.5");
#if !CCO_DEKO3D
    DefaultFlag("gpu_plugin", "xenos");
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
    REXLOG_INFO("wtno: disc {} at {}; loading {}", cco::disco::Actual(), root.string(), xex_image);
  }

  void OnPreLaunchModule() override {
    cco::disco::Instalar();
    cco::cpu::Configurar();
    cco::menu::Instalar();
#if defined(__SWITCH__)
    if (const int32_t mhz = REXCVAR_GET(cco_gpu_portatil_mhz); mhz > 0) {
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
