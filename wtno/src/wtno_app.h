// wtno-nx - Wolfenstein: The New Order (Xbox 360) on the Nintendo Switch, drawn with Vulkan (Mesa/NVK on Horizon).
//
// Next to the NRO (sdmc:/switch/wtno-nx/ on the console): disc1 ... disc4, each disc extracted whole (or
// game/disc1 ... game/disc4). Disc 1 installs the shared data, Discs 2 to 4 are played; swaps and relaunches are in
// disco.cpp. The four default.xex carry the same code (Title ID 425307F5), recompiled once.
//
// The renderer (src/native) is the app-owned Xenos Vulkan renderer of F.E.A.R. NX (infriker/fear-nx), itself from
// Project8 SW and nfsmw-nx: the game's own shaders are translated to SPIR-V by ReXGlue at run time and compiled by
// NVK, so every shader the game loads is drawn.

#pragma once

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>

#include <imgui.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/overlay/achievement_notification.h>

#include "disco.h"
#include "native/native_system.h"

REXCVAR_DECLARE(bool, gpu_implicit_lod_sampling);

namespace wtno {

// After a relaunch on another disc: one line over the game for its first seconds, then the dialog closes itself (a
// registered dialog makes the presenter paint from the UI thread, so it is not kept).
class DiscNotice final : public rex::ui::ImGuiDialog {
 public:
  DiscNotice(rex::ui::ImGuiDrawer* drawer, std::string text)
      : rex::ui::ImGuiDialog(drawer), text_(std::move(text)), start_(std::chrono::steady_clock::now()) {}

 protected:
  void OnDraw(ImGuiIO& io) override {
    if (std::chrono::steady_clock::now() - start_ > std::chrono::seconds(15)) {
      Close();
      return;
    }
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.12f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.6f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##wtno_disc_notice", nullptr, flags)) {
      ImGui::TextUnformatted("WOLFENSTEIN: THE NEW ORDER");
      ImGui::TextUnformatted(text_.c_str());
    }
    ImGui::End();
  }

 private:
  std::string text_;
  std::chrono::steady_clock::time_point start_;
};

}  // namespace wtno

class WtnoApp final : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
#if REX_PLATFORM_SWITCH
    // As F.E.A.R. NX: the Switch default before the TOML is read, so an explicit false there still wins.
    REXCVAR_SET(gpu_implicit_lod_sampling, true);
#endif
    return std::unique_ptr<WtnoApp>(new WtnoApp(ctx, "wtno-nx", PPCImageConfig));
  }

 protected:
  void OnPreSetup(rex::RuntimeConfig& config) override {
    // The app-owned Xenos Vulkan renderer is the default; nx_renderer = "xenos" selects the SDK's reference
    // backend for comparison.
    if (wtno_nx::native::Enabled()) {
      config.graphics = wtno_nx::native::CreateGraphicsSystem();
    }
  }

  void OnConfigurePaths(rex::PathConfig& paths) override {
    auto package = rex::filesystem::GetExecutableFolder();
#if REX_PLATFORM_SWITCH
    if (package.empty()) {
      package = "/switch/wtno-nx";
      paths.config_path = package / "wtno-nx.toml";
    }
#endif
    if (package.empty()) return;
    // The disc in the tray (wtno_disco.txt), else the first of disc1..4 (next to the NRO or under game/).
    if (REXCVAR_GET(game_data_root).empty()) {
      if (auto disco = wtno::disco::CarpetaInicial(package); !disco.empty()) paths.game_data_root = disco;
    }
    if (REXCVAR_GET(user_data_root).empty()) paths.user_data_root = package / "userdata";
    if (REXCVAR_GET(update_data_root).empty()) paths.update_data_root = package / "update";
    if (REXCVAR_GET(cache_root).empty()) paths.cache_root = package / "cache";
    if (REXCVAR_GET(metadata_root).empty()) paths.metadata_root = package / "metadata";
  }

  std::optional<rex::PathConfig> OnFinalizePaths(const rex::PathConfig& defaults,
                                                 std::function<void(rex::PathConfig)> resume) override {
    (void)resume;
    auto paths = defaults;
    // The TOML is read after OnConfigurePaths: explicit path settings there win.
    Override(REXCVAR_GET(game_data_root), paths.game_data_root);
    Override(REXCVAR_GET(user_data_root), paths.user_data_root);
    Override(REXCVAR_GET(update_data_root), paths.update_data_root);
    Override(REXCVAR_GET(cache_root), paths.cache_root);
    Override(REXCVAR_GET(metadata_root), paths.metadata_root);
    for (const auto* p : {&paths.user_data_root, &paths.update_data_root, &paths.cache_root, &paths.metadata_root}) {
      std::error_code ec;
      if (!p->empty()) std::filesystem::create_directories(*p, ec);
    }
    return paths;
  }

  void OnLoadXexImage(std::string& xex_image) override {
    std::error_code ec;
    const auto root = game_data_root();
    if (root.empty()) {
      REXLOG_ERROR("wtno-nx: no game found: extract each disc into disc1 ... disc4 next to the NRO");
      return;
    }
    for (const char* f : {"base/gameresources.index", "base/gameresources.resources", "base/streamed.resources",
                          "virtualtextures/_vmtr.pages"}) {
      if (!std::filesystem::exists(root / f, ec)) {
        REXLOG_ERROR("wtno-nx: {} is missing from {} (copy the whole extracted disc into its folder)", f,
                     root.string());
      }
    }
    REXLOG_INFO("wtno-nx {}: disc {} at {}; loading {}", WTNO_VERSION, wtno::disco::Actual(), root.string(),
                xex_image);
  }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override { drawer_ = drawer; }

  void OnPreLaunchModule() override {
    wtno::disco::Instalar();
    if (const std::string aviso = wtno::disco::AvisoRelanzamiento(); !aviso.empty() && drawer_) {
      // Dialogs belong to the UI thread; it deletes itself when closed.
      app_context().CallInUIThreadDeferred([drawer = drawer_, aviso] { new wtno::DiscNotice(drawer, aviso); });
    }
  }

 private:
  static void Override(const std::string& configured, std::filesystem::path& resolved) {
    if (!configured.empty()) resolved = configured;
  }

  rex::ui::ImGuiDrawer* drawer_ = nullptr;
};
