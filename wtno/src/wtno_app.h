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
#include <rex/system/util/xdbf_utils.h>
#include <rex/ui/overlay/achievement_notification.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

#include <fmt/format.h>

#include "wtno_cpu.h"
#include "wtno_disco.h"
#if WTNO_DEKO3D
#include "wtno_gpu.h"
#endif

#if defined(__SWITCH__)
#include <rex/ui/switch_apm.h>
#endif

// Handheld GPU clock through Horizon's own performance profiles (not an overclock), as ds2-nx and ds3-nx do.
REXCVAR_DEFINE_INT32(wtno_gpu_portatil_mhz, 0, "WTNO",
                     "GPU in handheld mode through Horizon's performance profiles: 460 or 384 MHz; 0 = use the "
                     "system setting")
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
    DefaultFlag("nfsmw_nativo_texturas_mb_max", "320");
    DefaultFlag("nfsmw_io_rangos_mb", "128");
    // id Tech 5 MegaTexture pages are 64 KB; default 256 KB floor skipped 100% of VT reads (0% cache hit, 37% re-reads).
    DefaultFlag("nfsmw_io_rangos_min_kb", "64");
    // Pipeline GPU earlier on 160-230 draw frames (cuts 5-10 ms/frame GPU idle gap).
    // Keep confianza=1 so dynamic UI/Scaleform vertex buffers never bind stale data across menu frames.
    DefaultFlag("nfsmw_dk_envio_parcial", "80");
    DefaultFlag("nfsmw_dk_geometria_confianza", "1");
    DefaultFlag("audio_switch_tramas_en_cola", "16");
#else
    DefaultFlag("gpu_plugin", "xenos");
    DefaultFlag("gpu_allow_invalid_fetch_constants", "true");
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
    EscribirNombresLogros();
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
  static std::string TomlString(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (unsigned char ch : s) {
      switch (ch) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\b': out += "\\b"; break;
        case '\t': out += "\\t"; break;
        case '\n': out += "\\n"; break;
        case '\f': out += "\\f"; break;
        case '\r': out += "\\r"; break;
        default:
          if (ch < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04X", unsigned(ch));
            out += buf;
          } else {
            out.push_back(char(ch));
          }
          break;
      }
    }
    out.push_back('"');
    return out;
  }

  // Writes <user_data_root>/achievements/names.toml from default.xex's XDBF on each start (only when changed),
  // with every achievement's id, gamerscore, flags, and localized strings so front-ends like PortZone can list them.
  void EscribirNombresLogros() {
    if (!runtime() || !runtime()->kernel_state()) return;
    auto* ks = runtime()->kernel_state();
    const auto& user_root = user_data_root();
    if (user_root.empty()) return;
    const rex::system::util::XdbfGameData db = ks->title_xdbf();
    if (!db.is_valid()) return;
    const auto entries = db.GetAchievements();
    if (entries.empty()) return;

    struct Lang {
      rex::system::XLanguage id;
      const char* key;
    };
    static constexpr Lang kLangs[] = {
        {rex::system::XLanguage::kEnglish, "english"},
        {rex::system::XLanguage::kJapanese, "japanese"},
        {rex::system::XLanguage::kGerman, "german"},
        {rex::system::XLanguage::kFrench, "french"},
        {rex::system::XLanguage::kSpanish, "spanish"},
        {rex::system::XLanguage::kItalian, "italian"},
        {rex::system::XLanguage::kKorean, "korean"},
        {rex::system::XLanguage::kTChinese, "tchinese"},
        {rex::system::XLanguage::kPortuguese, "portuguese"},
        {rex::system::XLanguage::kSChinese, "schinese"},
        {rex::system::XLanguage::kPolish, "polish"},
        {rex::system::XLanguage::kRussian, "russian"},
    };

    std::ostringstream text;
    text << "# The game's achievements, written from default.xex at each start.\n\n";
    text << "title_id = " << TomlString(fmt::format("{:08X}", ks->title_id())) << "\n";
    for (const auto& e : entries) {
      text << "\n[[achievements]]\n";
      text << "id = " << uint16_t(e.id) << "\n";
      text << "gamerscore = " << uint16_t(e.gamerscore) << "\n";
      text << "flags = " << uint32_t(e.flags) << "\n";
      bool any_lang = false;
      for (const Lang& l : kLangs) {
        if (db.title(l.id).empty()) continue;
        any_lang = true;
        text << "label_" << l.key << " = " << TomlString(db.GetStringTableEntry(l.id, uint16_t(e.label_id))) << "\n";
        text << "description_" << l.key << " = "
             << TomlString(db.GetStringTableEntry(l.id, uint16_t(e.description_id))) << "\n";
        text << "locked_" << l.key << " = "
             << TomlString(db.GetStringTableEntry(l.id, uint16_t(e.unachieved_id))) << "\n";
      }
      if (!any_lang) {
        const auto def = db.default_language();
        text << "label_english = " << TomlString(db.GetStringTableEntry(def, uint16_t(e.label_id))) << "\n";
        text << "description_english = " << TomlString(db.GetStringTableEntry(def, uint16_t(e.description_id)))
             << "\n";
        text << "locked_english = " << TomlString(db.GetStringTableEntry(def, uint16_t(e.unachieved_id))) << "\n";
      }
    }

    const std::string content = text.str();
    const std::filesystem::path path = user_root / "achievements" / "names.toml";
    {
      std::ifstream in(path, std::ios::binary);
      std::ostringstream old;
      if (in) old << in.rdbuf();
      if (in && old.str() == content) return;
    }
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
      std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
      out << content;
      if (!out.good()) {
        REXLOG_WARN("wtno: could not write {}", tmp.string());
        return;
      }
    }
    std::filesystem::remove(path, ec);
    std::filesystem::rename(tmp, path, ec);
    REXLOG_INFO("wtno: {} achievements written to {}{}", entries.size(), path.string(),
                ec ? " (rename failed: " + ec.message() + ")" : "");
  }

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
