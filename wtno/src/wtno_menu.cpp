// wtno - the port's graphics and performance options menu (modelled on ds2-nx's ds2_menu.cpp).
//
// ZL + ZR + Minus opens it over the game; the deko3d presenter paints it (sdk-patches/0012 and 0024: no ImGui, which
// would move presentation to the UI thread) and while it is open the game sees the controller idle. Up / Down choose
// the row, Left / Right change it (applied live in-game where supported), A saves to wtno_opciones.toml next to the
// NRO, B closes. Options marked with ! apply at the next start.

#include "wtno_menu.h"
#include "wtno_shaders.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/input/filtro_mando.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/ui/superposicion.h>

#if defined(__SWITCH__)
#include <switch.h>
#endif

// Performance preset: 0 = Custom, 1 = Xbox 360 (Stock), 2 = Balanced (default), 3 = Performance, 4 = Ultra Perf.
REXCVAR_DEFINE_INT32(wtno_preset, 2, "WTNO", "Graphics preset (0=custom, 1=stock, 2=balanced, 3=perf, 4=ultra)")
    .range(0, 4);

// Frame rate lock: 30 = 30 FPS (r_swapInterval=2 + pacer), 60 = 60 FPS (default), 0 = Unlocked.
REXCVAR_DEFINE_INT32(wtno_fps_lock, 60, "WTNO", "FPS lock: 30, 60, or 0 (unlocked)").range(0, 60);

// Renderer output & post-process options.
REXCVAR_DEFINE_INT32(wtno_fsr, 50, "WTNO", "AMD FSR 1.0 EASU+RCAS sharpness percent (0=off, 25, 50, 75, 100)")
    .range(0, 100);
REXCVAR_DEFINE_BOOL(wtno_fxaa, false, "WTNO", "FXAA in the output pass (options menu)");
REXCVAR_DEFINE_BOOL(wtno_grano_pelicula, false, "WTNO", "Film grain in the composite pass (options menu)");
REXCVAR_DEFINE_BOOL(wtno_luz_volumetrica, false, "WTNO", "Volumetric light shafts (deko3d hook, options menu)");
REXCVAR_DEFINE_INT32(wtno_brillo, 0, "WTNO", "Brightness in the output pass, -5 to +5 (options menu)").range(-5, 5);
REXCVAR_DEFINE_INT32(wtno_gamma, 100, "WTNO", "Gamma in the output pass in hundredths, 80 to 120 (options menu)")
    .range(80, 120);

// Live id Tech 5 engine graphics options (ONLY CVars that default to enabled=0 on Xbox 360; written to +0x20/+0x24).
REXCVAR_DEFINE_INT32(wtno_escala_render, 75, "WTNO",
                     "3D render resolution scale percent via rs_forceFractionX/Y (50..100; HUD stays 720p)")
    .range(50, 100);
REXCVAR_DEFINE_INT32(wtno_resolucion_sombras, 512, "WTNO", "Dim shadow map resolution cap (r_dimShadowResolutionCap)")
    .range(256, 768);
REXCVAR_DEFINE_INT32(wtno_distancia_lod, 75, "WTNO", "LOD distance scale percent (r_distanceScaleLOD: 50, 75, 100)")
    .range(50, 100);
REXCVAR_DEFINE_BOOL(wtno_sombras, true, "WTNO", "Dynamic shadows (r_skipShadows)");
REXCVAR_DEFINE_BOOL(wtno_sombras_tenues, true, "WTNO", "Dim shadows (r_skipDimShadows)");
REXCVAR_DEFINE_BOOL(wtno_iluminacion_dinamica, true, "WTNO", "Dynamic lighting (r_skipDynamicLighting)");
REXCVAR_DEFINE_BOOL(wtno_luces_mezcla, true, "WTNO", "Blend lights (r_skipBlendLights)");
REXCVAR_DEFINE_BOOL(wtno_particulas, true, "WTNO", "Particles (r_skipParticles)");
REXCVAR_DEFINE_BOOL(wtno_decals, true, "WTNO", "Decals (r_skipDecals)");
REXCVAR_DEFINE_BOOL(wtno_niebla, true, "WTNO", "Fog (r_skipFog)");
REXCVAR_DEFINE_BOOL(wtno_destellos, true, "WTNO", "Lens flares and glare (r_skipFlares / Glare)");
REXCVAR_DEFINE_BOOL(wtno_distorsion, true, "WTNO", "Heat/refraction distortion surfaces (r_skipDistortionSurfaces)");
REXCVAR_DEFINE_BOOL(wtno_detalle, true, "WTNO", "Detail meshes (r_skipDetail)");
REXCVAR_DEFINE_BOOL(wtno_tela, false, "WTNO", "Cloth simulation (r_skipCloth)");
REXCVAR_DEFINE_INT32(wtno_job_threads, 2, "WTNO", "Engine job worker threads: 0=stock(6), 2-4 tuned for Switch 3 cores")
    .range(0, 4);
// Older configs saved 1 even when the engine actually received 16. Keep that
// streaming rate until the player explicitly opts into a lower page budget.
REXCVAR_DEFINE_BOOL(wtno_limit_vt, false, "WTNO", "Use custom VT pages/frame during gameplay");
REXCVAR_DEFINE_INT32(wtno_vt_max_ppf, 1, "WTNO", "Virtual Texture max transcoded pages per frame (vt_maxPPF: 1..16)")
    .range(1, 16);
REXCVAR_DEFINE_INT32(wtno_max_voces, 24, "WTNO", "Max simultaneous audio emitter channels (s_maxEmitterChannels: 12..1024)")
    .range(12, 1024);
REXCVAR_DEFINE_BOOL(wtno_audio_reverb, false, "WTNO", "XAudio2 software reverb DSP (s_reverb)");

REXCVAR_DECLARE(int32_t, wtno_gpu_portatil_mhz);        // wtno_app.h
#if WTNO_DEKO3D
REXCVAR_DECLARE(bool, wtno_oclusion_real);              // wtno_gpu.cpp
#endif
REXCVAR_DECLARE(int32_t, nfsmw_nativo_anisotropico);    // sdk/src/x360/deko/texturas.cpp
REXCVAR_DECLARE(bool, nfsmw_dk_compilar_en_fondo);      // sdk/src/x360/deko/dibujos.cpp
REXCVAR_DECLARE(int32_t, audio_switch_tramas_en_cola);  // sdk/src/audio/switch/switch_audio_system.cpp
REXCVAR_DECLARE(double, input_vibracion_fuerza);        // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(int32_t, input_gyro_modo);               // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(double, input_gyro_sens);
REXCVAR_DECLARE(bool, input_gyro_invertir_y);
REXCVAR_DECLARE(bool, switch_contador_fps);             // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(bool, switch_volcado_pedido);           // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(bool, switch_captura_pedida);           // sdk/src/input/switch/switch_input_driver.cpp
REXCVAR_DECLARE(bool, switch_omitir_pedido);            // sdk/src/input/switch/switch_input_driver.cpp

namespace wtno::menu {
namespace {

#if defined(__SWITCH__)
constexpr uint64_t kCombinacion = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus;
constexpr uint64_t kCombinacionVolcado = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Left;
constexpr uint64_t kCombinacionCaptura = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Down;
constexpr uint64_t kCombinacionOmitir = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Right;
constexpr uint64_t kArriba = HidNpadButton_Up | HidNpadButton_StickLUp;
constexpr uint64_t kAbajo = HidNpadButton_Down | HidNpadButton_StickLDown;
constexpr uint64_t kIzquierda = HidNpadButton_Left | HidNpadButton_StickLLeft;
constexpr uint64_t kDerecha = HidNpadButton_Right | HidNpadButton_StickLRight;
constexpr uint64_t kAceptar = HidNpadButton_A;
constexpr uint64_t kCerrar = HidNpadButton_B;
#else
constexpr uint64_t kCombinacion = 0, kCombinacionVolcado = 0, kCombinacionCaptura = 0, kCombinacionOmitir = 0,
                   kArriba = 0, kAbajo = 0, kIzquierda = 0, kDerecha = 0, kAceptar = 0, kCerrar = 0;
#endif

constexpr size_t kFilasVisibles = 12;

std::atomic<bool> g_invitado_sucio{true};

void MarcarSucio() { g_invitado_sucio.store(true, std::memory_order_release); }

void AplicarPreset(int32_t preset) {
  if (preset <= 0 || preset > 4) return;
  // 1=Xbox 360 Stock, 2=Balanced, 3=Performance, 4=Ultra Perf
  static constexpr int32_t kEscala[] = {75, 100, 75, 67, 50};
  static constexpr int32_t kFsr[] = {50, 0, 50, 75, 75};
  static constexpr int32_t kSombrasRes[] = {512, 768, 512, 384, 256};
  static constexpr int32_t kLod[] = {75, 100, 75, 75, 50};
  static constexpr int32_t kVtPpf[] = {1, 16, 1, 1, 1};
  static constexpr int32_t kVoces[] = {24, 64, 24, 20, 16};
  const bool s = (preset == 1);
  const bool b = (preset <= 2);
  const bool p = (preset <= 3);
  REXCVAR_SET(wtno_escala_render, kEscala[preset]);
  REXCVAR_SET(wtno_fsr, kFsr[preset]);
  REXCVAR_SET(wtno_resolucion_sombras, kSombrasRes[preset]);
  REXCVAR_SET(wtno_distancia_lod, kLod[preset]);
  REXCVAR_SET(wtno_limit_vt, false);
  REXCVAR_SET(wtno_vt_max_ppf, kVtPpf[preset]);
  REXCVAR_SET(wtno_max_voces, kVoces[preset]);
  REXCVAR_SET(wtno_audio_reverb, s);
  REXCVAR_SET(wtno_sombras, p);
  REXCVAR_SET(wtno_sombras_tenues, b);
  REXCVAR_SET(wtno_iluminacion_dinamica, true);
  REXCVAR_SET(wtno_luces_mezcla, p);
  REXCVAR_SET(wtno_luz_volumetrica, s);
  REXCVAR_SET(wtno_particulas, p);
  REXCVAR_SET(wtno_decals, p);
  REXCVAR_SET(wtno_niebla, b);
  REXCVAR_SET(wtno_destellos, b);
  REXCVAR_SET(wtno_distorsion, true);
  REXCVAR_SET(wtno_detalle, b);
  REXCVAR_SET(wtno_tela, s);
  REXCVAR_SET(wtno_grano_pelicula, s);
  REXCVAR_SET(wtno_fxaa, false);
  MarcarSucio();
}

// One row: its values as shown and as saved, which one is current, and how to apply one.
struct Fila {
  const char* nombre;
  const char* cvar;  // saved as "cvar = valor"
  std::vector<std::string> textos;
  std::vector<std::string> valores;
  std::function<size_t()> actual;
  std::function<void(size_t)> aplicar;
  bool al_reiniciar;  // applies at the next start
  bool parte_preset = false;
  long pendiente = -1;
  size_t Indice() const { return pendiente >= 0 ? size_t(pendiente) : actual(); }
};

size_t Cercano(const std::vector<double>& opciones, double v) {
  size_t mejor = 0;
  for (size_t i = 1; i < opciones.size(); ++i)
    if (std::fabs(opciones[i] - v) < std::fabs(opciones[mejor] - v)) mejor = i;
  return mejor;
}

std::vector<Fila>& Filas() {
  static std::vector<Fila> filas = [] {
    std::vector<Fila> f;
    auto agregar_bool = [&](const char* nombre, const char* cvar, std::function<bool()> get,
                            std::function<void(bool)> set, bool parte_preset = true) {
      f.push_back({nombre, cvar, {"OFF", "ON"}, {"false", "true"},
                   [get] { return size_t(get()); },
                   [set](size_t i) {
                     set(i == 1);
                     MarcarSucio();
                   },
                   false, parte_preset});
    };

    f.push_back({"PRESET", "wtno_preset", {"CUSTOM", "XBOX 360", "BALANCED", "PERFORMANCE", "ULTRA PERF"},
                 {"0", "1", "2", "3", "4"},
                 [] { return size_t(std::clamp(REXCVAR_GET(wtno_preset), 0, 4)); },
                 [](size_t i) {
                   REXCVAR_SET(wtno_preset, int32_t(i));
                   AplicarPreset(int32_t(i));
                 },
                 false, false});

    f.push_back({"FPS LOCK", "wtno_fps_lock", {"30 FPS", "60 FPS", "UNLOCKED"}, {"30", "60", "0"},
                 [] {
                   const int32_t v = REXCVAR_GET(wtno_fps_lock);
                   return v <= 0 ? 2u : (v <= 45 ? 0u : 1u);
                 },
                 [](size_t i) {
                   static constexpr int32_t kFps[] = {30, 60, 0};
                   REXCVAR_SET(wtno_fps_lock, kFps[i]);
                   MarcarSucio();
                 },
                 false, false});

    f.push_back({"RENDER SCALE", "wtno_escala_render",
                 {"50% (360P)", "60% (432P)", "67% (480P)", "75% (540P)", "85% (612P)", "100% (720P)"},
                 {"50", "60", "67", "75", "85", "100"},
                 [] { return Cercano({50, 60, 67, 75, 85, 100}, REXCVAR_GET(wtno_escala_render)); },
                 [](size_t i) {
                   static constexpr int32_t kEsc[] = {50, 60, 67, 75, 85, 100};
                   REXCVAR_SET(wtno_escala_render, kEsc[i]);
                   MarcarSucio();
                 },
                 false, true});

    f.push_back({"AMD FSR 1.0", "wtno_fsr", {"OFF", "LOW", "MEDIUM", "HIGH", "MAX"},
                 {"0", "25", "50", "75", "100"},
                 [] { return Cercano({0, 25, 50, 75, 100}, REXCVAR_GET(wtno_fsr)); },
                 [](size_t i) {
                   static constexpr int32_t kFsr[] = {0, 25, 50, 75, 100};
                   REXCVAR_SET(wtno_fsr, kFsr[i]);
                 },
                 false, true});

    f.push_back({"SHADOW RES", "wtno_resolucion_sombras", {"256", "384", "512", "768"}, {"256", "384", "512", "768"},
                 [] { return Cercano({256, 384, 512, 768}, REXCVAR_GET(wtno_resolucion_sombras)); },
                 [](size_t i) {
                   static constexpr int32_t kRes[] = {256, 384, 512, 768};
                   REXCVAR_SET(wtno_resolucion_sombras, kRes[i]);
                   MarcarSucio();
                 },
                 false, true});

    f.push_back({"LOD DISTANCE", "wtno_distancia_lod", {"50%", "75%", "100%"}, {"50", "75", "100"},
                 [] { return Cercano({50, 75, 100}, REXCVAR_GET(wtno_distancia_lod)); },
                 [](size_t i) {
                   static constexpr int32_t kLod[] = {50, 75, 100};
                   REXCVAR_SET(wtno_distancia_lod, kLod[i]);
                   MarcarSucio();
                 },
                 false, true});

    // The handheld GPU clock through Horizon's own profiles (not an overclock). Docked is always 768 MHz.
    f.push_back({"GPU (HANDHELD)", "wtno_gpu_portatil_mhz", {"SYSTEM", "384 MHZ", "460 MHZ"}, {"0", "384", "460"},
                 [] { return Cercano({0, 384, 460}, REXCVAR_GET(wtno_gpu_portatil_mhz)); },
                 [](size_t i) {
                   static constexpr int32_t kMhz[] = {0, 384, 460};
                   REXCVAR_SET(wtno_gpu_portatil_mhz, kMhz[i]);
                 },
                 true, false});

    f.push_back({"CPU JOB THREADS", "wtno_job_threads", {"STOCK (6)", "2", "3", "4"}, {"0", "2", "3", "4"},
                 [] { return Cercano({0, 2, 3, 4}, REXCVAR_GET(wtno_job_threads)); },
                 [](size_t i) {
                   static constexpr int32_t kHilos[] = {0, 2, 3, 4};
                   REXCVAR_SET(wtno_job_threads, kHilos[i]);
                   MarcarSucio();
                 },
                 false, false});

    agregar_bool("LIMIT VT UPDATES", "wtno_limit_vt", [] { return REXCVAR_GET(wtno_limit_vt); },
                 [](bool v) { REXCVAR_SET(wtno_limit_vt, v); });
    f.push_back({"VT LIMIT PAGES/FRAME", "wtno_vt_max_ppf", {"1 (SMOOTH)", "2 (FAST)", "4", "8", "16 (STOCK)"},
                 {"1", "2", "4", "8", "16"},
                 [] { return Cercano({1, 2, 4, 8, 16}, REXCVAR_GET(wtno_vt_max_ppf)); },
                 [](size_t i) {
                   static constexpr int32_t kPpf[] = {1, 2, 4, 8, 16};
                   REXCVAR_SET(wtno_vt_max_ppf, kPpf[i]);
                   MarcarSucio();
                 },
                 false, true});

    f.push_back({"MAX AUDIO VOICES", "wtno_max_voces", {"16", "20 (PERF)", "24 (BAL)", "32", "64", "STOCK"},
                 {"16", "20", "24", "32", "64", "1024"},
                 [] { return Cercano({16, 20, 24, 32, 64, 1024}, REXCVAR_GET(wtno_max_voces)); },
                 [](size_t i) {
                   static constexpr int32_t kVoces[] = {16, 20, 24, 32, 64, 1024};
                   REXCVAR_SET(wtno_max_voces, kVoces[i]);
                   MarcarSucio();
                 },
                 false, true});

    agregar_bool("AUDIO REVERB", "wtno_audio_reverb", [] { return REXCVAR_GET(wtno_audio_reverb); },
                 [](bool v) { REXCVAR_SET(wtno_audio_reverb, v); });

    f.push_back({"SHADER COMPILE", "nfsmw_dk_compilar_en_fondo", {"IMMEDIATE", "BACKGROUND"}, {"false", "true"},
                 [] { return size_t(REXCVAR_GET(nfsmw_dk_compilar_en_fondo)); },
                 [](size_t i) {
                   rex::cvar::SetFlagByName("nfsmw_dk_compilar_en_fondo", i == 1 ? "true" : "false");
                 },
                 true, false});

    f.push_back({"TEXTURE FILTERING", "nfsmw_nativo_anisotropico", {"TRILINEAR", "2x", "4x", "8x", "16x"},
                 {"0", "2", "4", "8", "16"},
                 [] { return Cercano({0, 2, 4, 8, 16}, REXCVAR_GET(nfsmw_nativo_anisotropico)); },
                 [](size_t i) {
                   rex::cvar::SetFlagByName("nfsmw_nativo_anisotropico", std::array{"0", "2", "4", "8", "16"}[i]);
                 },
                 true, false});

    agregar_bool("ANTI-ALIASING", "wtno_fxaa", [] { return REXCVAR_GET(wtno_fxaa); },
                 [](bool v) { REXCVAR_SET(wtno_fxaa, v); });
    agregar_bool("SHADOWS", "wtno_sombras", [] { return REXCVAR_GET(wtno_sombras); },
                 [](bool v) { REXCVAR_SET(wtno_sombras, v); });
    agregar_bool("DIM SHADOWS", "wtno_sombras_tenues", [] { return REXCVAR_GET(wtno_sombras_tenues); },
                 [](bool v) { REXCVAR_SET(wtno_sombras_tenues, v); });
    agregar_bool("DYNAMIC LIGHTING", "wtno_iluminacion_dinamica", [] { return REXCVAR_GET(wtno_iluminacion_dinamica); },
                 [](bool v) { REXCVAR_SET(wtno_iluminacion_dinamica, v); });
    agregar_bool("BLEND LIGHTS", "wtno_luces_mezcla", [] { return REXCVAR_GET(wtno_luces_mezcla); },
                 [](bool v) { REXCVAR_SET(wtno_luces_mezcla, v); });
    agregar_bool("VOLUMETRIC LIGHT", "wtno_luz_volumetrica", [] { return REXCVAR_GET(wtno_luz_volumetrica); },
                 [](bool v) { REXCVAR_SET(wtno_luz_volumetrica, v); });
    agregar_bool("PARTICLES", "wtno_particulas", [] { return REXCVAR_GET(wtno_particulas); },
                 [](bool v) { REXCVAR_SET(wtno_particulas, v); });
    agregar_bool("DECALS", "wtno_decals", [] { return REXCVAR_GET(wtno_decals); },
                 [](bool v) { REXCVAR_SET(wtno_decals, v); });
    agregar_bool("FOG", "wtno_niebla", [] { return REXCVAR_GET(wtno_niebla); },
                 [](bool v) { REXCVAR_SET(wtno_niebla, v); });
    agregar_bool("FLARES & GLARE", "wtno_destellos", [] { return REXCVAR_GET(wtno_destellos); },
                 [](bool v) { REXCVAR_SET(wtno_destellos, v); });
    agregar_bool("DISTORTION", "wtno_distorsion", [] { return REXCVAR_GET(wtno_distorsion); },
                 [](bool v) { REXCVAR_SET(wtno_distorsion, v); });
    agregar_bool("DETAIL MESHES", "wtno_detalle", [] { return REXCVAR_GET(wtno_detalle); },
                 [](bool v) { REXCVAR_SET(wtno_detalle, v); });
    agregar_bool("CLOTH PHYSICS", "wtno_tela", [] { return REXCVAR_GET(wtno_tela); },
                 [](bool v) { REXCVAR_SET(wtno_tela, v); });
    agregar_bool("FILM GRAIN", "wtno_grano_pelicula", [] { return REXCVAR_GET(wtno_grano_pelicula); },
                 [](bool v) { REXCVAR_SET(wtno_grano_pelicula, v); });

    {
      Fila b{"BRIGHTNESS", "wtno_brillo", {}, {}, [] { return size_t(REXCVAR_GET(wtno_brillo) + 5); },
             [](size_t i) { REXCVAR_SET(wtno_brillo, int32_t(i) - 5); }, false, false};
      for (int v = -5; v <= 5; ++v) {
        b.textos.push_back(v > 0 ? "+" + std::to_string(v) : std::to_string(v));
        b.valores.push_back(std::to_string(v));
      }
      f.push_back(std::move(b));
    }
    {
      Fila g{"GAMMA", "wtno_gamma", {}, {}, [] { return size_t((REXCVAR_GET(wtno_gamma) - 80) / 5); },
             [](size_t i) { REXCVAR_SET(wtno_gamma, int32_t(80 + i * 5)); }, false, false};
      for (int v = 80; v <= 120; v += 5) {
        char t[8];
        std::snprintf(t, sizeof(t), "%d.%02d", v / 100, v % 100);
        g.textos.push_back(t);
        g.valores.push_back(std::to_string(v));
      }
      f.push_back(std::move(g));
    }

    f.push_back({"AUDIO BUFFER", "audio_switch_tramas_en_cola", {"53 MS", "85 MS", "117 MS"}, {"10", "16", "22"},
                 [] { return Cercano({10, 16, 22}, REXCVAR_GET(audio_switch_tramas_en_cola)); },
                 [](size_t i) { rex::cvar::SetFlagByName("audio_switch_tramas_en_cola", std::array{"10", "16", "22"}[i]); },
                 true, false});

    f.push_back({"GYRO AIM", "input_gyro_modo", {"OFF", "ALWAYS", "ONLY WHILE ZL"}, {"0", "1", "2"},
                 [] { return size_t(std::clamp(REXCVAR_GET(input_gyro_modo), 0, 2)); },
                 [](size_t i) { REXCVAR_SET(input_gyro_modo, int32_t(i)); }, false, false});
    f.push_back({"GYRO SENSITIVITY", "input_gyro_sens", {"25%", "50%", "75%", "100%", "150%", "200%", "300%"},
                 {"0.25", "0.5", "0.75", "1.0", "1.5", "2.0", "3.0"},
                 [] { return Cercano({0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0}, REXCVAR_GET(input_gyro_sens)); },
                 [](size_t i) {
                   static constexpr double kSens[] = {0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0};
                   REXCVAR_SET(input_gyro_sens, kSens[i]);
                 },
                 false, false});
    f.push_back({"GYRO INVERT Y", "input_gyro_invertir_y", {"OFF", "ON"}, {"false", "true"},
                 [] { return size_t(REXCVAR_GET(input_gyro_invertir_y)); },
                 [](size_t i) { REXCVAR_SET(input_gyro_invertir_y, i == 1); }, false, false});
    f.push_back({"VIBRATION", "input_vibracion_fuerza", {"OFF", "25%", "50%", "75%", "100%"},
                 {"0.0", "0.25", "0.5", "0.75", "1.0"},
                 [] { return Cercano({0, 0.25, 0.5, 0.75, 1.0}, REXCVAR_GET(input_vibracion_fuerza)); },
                 [](size_t i) {
                   static constexpr double kFuerza[] = {0.0, 0.25, 0.5, 0.75, 1.0};
                   REXCVAR_SET(input_vibracion_fuerza, kFuerza[i]);
                 },
                 false, false});

    f.push_back({"FPS COUNTER", "switch_contador_fps", {"OFF", "ON"}, {"false", "true"},
                 [] { return size_t(REXCVAR_GET(switch_contador_fps)); },
                 [](size_t i) { REXCVAR_SET(switch_contador_fps, i == 1); }, false, false});
    return f;
  }();
  return filas;
}

struct Estado {
  std::mutex candado;
  bool abierto = false;
  size_t fila = 0;
  size_t desplazamiento = 0;
  std::string aviso;
  std::array<uint64_t, 8> antes{};
  std::atomic<bool> aviso_activo{false};
  std::chrono::steady_clock::time_point aviso_fin{};
};
Estado& ElEstado() {
  static Estado e;
  return e;
}

std::filesystem::path Fichero() { return rex::filesystem::GetExecutableFolder() / "wtno_opciones.toml"; }

std::string Relleno(std::string s, size_t ancho) {
  if (s.size() < ancho) s.append(ancho - s.size(), ' ');
  return s;
}

void Pintar(Estado& e) {
  const auto& filas = Filas();
  const size_t total = filas.size();
  if (e.fila < e.desplazamiento) e.desplazamiento = e.fila;
  if (e.fila >= e.desplazamiento + kFilasVisibles) e.desplazamiento = e.fila - kFilasVisibles + 1;
  const size_t fin = std::min(total, e.desplazamiento + kFilasVisibles);

  std::vector<std::string> lineas;
  char cabecera[96];
  std::snprintf(cabecera, sizeof(cabecera), "\x02WTNO %s [%s] - GRAPHICS (%zu/%zu)",
                WTNO_VERSION, WTNO_COMMIT, e.fila + 1, total);
  lineas.push_back(cabecera);
  lineas.push_back(e.desplazamiento > 0 ? "\x03  ^ MORE ABOVE ^" : "");
  for (size_t i = e.desplazamiento; i < fin; ++i) {
    const Fila& f = filas[i];
    const size_t v = std::min(f.Indice(), f.textos.size() - 1);
    std::string linea =
        std::string(i == e.fila ? "\x01" : "") + " " + Relleno(f.nombre, 20) + "< " + f.textos[v] + " >";
    if (f.al_reiniciar) linea += " !";
    lineas.push_back(linea);
  }
  lineas.push_back(fin < total ? "\x03  v MORE BELOW v" : "");
  lineas.push_back("\x03 ! APPLIES AT NEXT START. DOCKED GPU: 768 MHZ");
  lineas.push_back("\x03 UP/DOWN: ROW  LEFT/RIGHT: CHANGE  A: SAVE  B: CLOSE");
  if (!e.aviso.empty()) lineas.push_back("\x02 " + e.aviso);
  rex::ui::FijarSuperposicion(std::move(lineas));
}

bool Guardar() {
  FILE* f = std::fopen(Fichero().string().c_str(), "w");
  if (!f) return false;
  bool ok = std::fprintf(f, "# wtno-nx: the options menu's choices (ZL + ZR + Minus). Read at start, over wtno.toml.\n") > 0;
  for (const Fila& fila : Filas()) {
    const size_t v = std::min(fila.Indice(), fila.valores.size() - 1);
    ok = std::fprintf(f, "%s = %s\n", fila.cvar, fila.valores[v].c_str()) > 0 && ok;
  }
  return std::fclose(f) == 0 && ok;
}

bool Filtro(size_t ranura, uint64_t botones) {
  Estado& e = ElEstado();
  std::lock_guard<std::mutex> cerrojo(e.candado);
  const size_t s = ranura < e.antes.size() ? ranura : e.antes.size() - 1;
  const uint64_t nuevos = botones & ~e.antes[s];
  e.antes[s] = botones;
  if (!e.abierto) {
    if (kCombinacionVolcado && (botones & kCombinacionVolcado) == kCombinacionVolcado &&
        (nuevos & kCombinacionVolcado)) {
      REXCVAR_SET(switch_volcado_pedido, true);
      REXCVAR_SET(switch_captura_pedida, true);
      wtno::shaders::RequestDump();
      REXLOG_INFO("[gpu] glitch dump requested via ZL + ZR + Left (shaders + volcado + captura + trace)");
      return true;
    }
    if (kCombinacionCaptura && (botones & kCombinacionCaptura) == kCombinacionCaptura &&
        (nuevos & kCombinacionCaptura)) {
      REXCVAR_SET(switch_captura_pedida, true);
      REXLOG_INFO("[gpu] captura requested via ZL + ZR + Down");
      return true;
    }
    if (kCombinacionOmitir && (botones & kCombinacionOmitir) == kCombinacionOmitir &&
        (nuevos & kCombinacionOmitir)) {
      REXCVAR_SET(switch_omitir_pedido, true);
      REXLOG_INFO("[gpu] skip/safe mode cycle requested via ZL + ZR + Right");
      return true;
    }
    if (!kCombinacion || (botones & kCombinacion) != kCombinacion || !(nuevos & kCombinacion)) return false;
    e.abierto = true;
    e.aviso_activo.store(false, std::memory_order_release);
    e.aviso.clear();
    REXLOG_INFO("wtno: menu de opciones abierto");
    Pintar(e);
    return true;
  }
  auto& filas = Filas();
  if (nuevos & kCerrar) {
    e.abierto = false;
    rex::ui::FijarSuperposicion({});
    REXLOG_INFO("wtno: menu de opciones cerrado");
    return true;
  }
  if (nuevos & (kArriba | kAbajo)) {
    const size_t n = filas.size();
    e.fila = (nuevos & kAbajo) ? (e.fila + 1) % n : (e.fila + n - 1) % n;
    e.aviso.clear();
    Pintar(e);
  } else if (nuevos & (kIzquierda | kDerecha)) {
    Fila& f = filas[e.fila];
    const size_t n = f.textos.size(), v = std::min(f.Indice(), n - 1);
    const size_t nuevo = (nuevos & kDerecha) ? std::min(v + 1, n - 1) : (v > 0 ? v - 1 : 0);
    if (nuevo != v) {
      if (f.al_reiniciar) {
        f.pendiente = long(nuevo);
      } else {
        f.aplicar(nuevo);
        if (f.parte_preset && REXCVAR_GET(wtno_preset) != 0) {
          REXCVAR_SET(wtno_preset, 0);
        }
      }
      REXLOG_INFO("wtno: opcion {} = {}", f.nombre, f.textos[nuevo]);
    }
    e.aviso = f.al_reiniciar ? "SAVE (A) AND RESTART THE GAME FOR THIS ONE" : "";
    Pintar(e);
  } else if (nuevos & kAceptar) {
    const bool ok = Guardar();
    e.aviso = ok ? "SAVED" : "COULD NOT SAVE (SD CARD?)";
    REXLOG_INFO("wtno: opciones guardadas en {} ({})", Fichero().string(), ok ? "ok" : "FALLO");
    Pintar(e);
  }
  return true;  // the game does not see the controller while the menu is open
}

inline int32_t LeerCVar(rex::memory::Memory* mem, uint32_t addr) {
  volatile uint32_t* slot = mem->TranslateVirtual<uint32_t*>(addr);
  return static_cast<int32_t>(__builtin_bswap32(*slot));
}

inline void EscribirCVar(rex::memory::Memory* mem, uint32_t addr, int32_t valor) {
  // Guest workers read these settings throughout the frame. Recheck every
  // swap so the guest can reset them on a level load, but avoid dirtying
  // shared cache lines while the settings already match.
  volatile uint32_t* slot = mem->TranslateVirtual<uint32_t*>(addr);
  const uint32_t encoded = __builtin_bswap32(static_cast<uint32_t>(valor));
  if (*slot != encoded) *slot = encoded;
}

inline void EscribirCVarFloat(rex::memory::Memory* mem, uint32_t addr, float valor) {
  EscribirCVar(mem, addr, std::bit_cast<int32_t>(valor));
}

inline void EscribirCVarConFlag(rex::memory::Memory* mem, uint32_t base_addr, int32_t valor) {
  // Write +0x20 (int), +0x24 (float) and set CVAR_MODIFIED (0x20000 at +0x34) when the value changed.
  volatile uint32_t* slot_i = mem->TranslateVirtual<uint32_t*>(base_addr + 0x20u);
  const uint32_t encoded_i = __builtin_bswap32(static_cast<uint32_t>(valor));
  if (*slot_i != encoded_i) {
    *slot_i = encoded_i;
    EscribirCVarFloat(mem, base_addr + 0x24u, static_cast<float>(valor));
    volatile uint32_t* slot_flags = mem->TranslateVirtual<uint32_t*>(base_addr + 0x34u);
    const uint32_t flags = __builtin_bswap32(*slot_flags);
    *slot_flags = __builtin_bswap32(flags | 0x20000u);
  }
}

// FXAA, AMD FSR 1.0, brightness and gamma in the output pass.
class Ganchos : public rex::x360::RenderHooks {
 public:
  bool Fxaa() override { return REXCVAR_GET(wtno_fxaa); }
  bool Fsr() override { return REXCVAR_GET(wtno_fsr) > 0; }
  float FsrNitidez() override { return float(std::clamp(REXCVAR_GET(wtno_fsr), 0, 100)) * 0.01f; }
  rex::x360::PostProcess Posproceso() override {
    rex::x360::PostProcess p;
    const int32_t brillo = REXCVAR_GET(wtno_brillo), gamma = REXCVAR_GET(wtno_gamma);
    p.activo = brillo != 0 || gamma != 100;
    p.brillo = float(brillo) * 0.02f;
    p.gamma = float(gamma) / 100.0f;
    return p;
  }
  uint64_t VersionPosproceso() override {
    return uint64_t(REXCVAR_GET(wtno_brillo) + 100) * 1000 + uint64_t(REXCVAR_GET(wtno_gamma));
  }
};

}  // namespace

void CargarOpciones() {
  std::error_code ec;
  if (!std::filesystem::exists(Fichero(), ec)) return;
  rex::cvar::LoadConfig(Fichero());
  MarcarSucio();
  REXLOG_INFO("wtno: opciones de {} (preset {}, fps {}, escala {}%, FSR {}%, GPU {} MHz, sombras {}@{}px, audio_q {})",
              Fichero().string(), REXCVAR_GET(wtno_preset), REXCVAR_GET(wtno_fps_lock),
              REXCVAR_GET(wtno_escala_render), REXCVAR_GET(wtno_fsr), REXCVAR_GET(wtno_gpu_portatil_mhz),
              REXCVAR_GET(wtno_sombras), REXCVAR_GET(wtno_resolucion_sombras), REXCVAR_GET(audio_switch_tramas_en_cola));
}

void Instalar() {
  rex::input::FijarFiltroMando(&Filtro);
  REXLOG_INFO("wtno: menu de opciones con ZL + ZR + Menos");
}

void SincronizarInvitado(rex::memory::Memory* mem, bool en_escena_3d) {
  if (!mem) return;
  g_invitado_sucio.store(false, std::memory_order_relaxed);

  // When real hardware EVENT_WRITE_ZPD is enabled, let id Tech 5's native GPU occlusion culling and
  // dim-shadow query culling prune occluded rooms, models, lights, and flares cleanly.
#if WTNO_DEKO3D
  const bool oclusion_real = REXCVAR_GET(wtno_oclusion_real);
#else
  const bool oclusion_real = false;
#endif
  const int32_t saltar_gpu_cull = oclusion_real ? 0 : 1;
  EscribirCVar(mem, 0x834B70D0u, saltar_gpu_cull);       // r_skipNodeGPUCulling
  EscribirCVar(mem, 0x834B7170u, saltar_gpu_cull);       // r_skipAreaGPUCulling
  EscribirCVar(mem, 0x834B7210u, saltar_gpu_cull);       // r_skipModelGPUCulling
  EscribirCVar(mem, 0x834B72B0u, saltar_gpu_cull);       // r_skipLightGPUCulling
  EscribirCVar(mem, 0x834B7EE0u, oclusion_real ? 1 : 0); // r_dimShadowUseQuery

  // Guest swap interval matching FPS LOCK (2 = 30 Hz, 1 = 60 Hz, 0 = unlocked).
  const int32_t fps_lock = REXCVAR_GET(wtno_fps_lock);
  const int32_t swap_interval = fps_lock <= 0 ? 0 : (fps_lock <= 45 ? 2 : 1);
  EscribirCVar(mem, 0x834B96E0u, swap_interval);  // r_swapInterval
  // Disable fixed-tic (Xbox 360 default 1) so frames below 30/60 FPS run real-time simulation (up to 50 ms / 20 FPS).
  EscribirCVar(mem, 0x83448BA0u, 0);              // com_fixedTic

  // Native id Tech 5 3D resolution scaling (HUD/UI remains 1280x720), shadow map cap, and LOD distance.
  const float escala = float(std::clamp(REXCVAR_GET(wtno_escala_render), 50, 100)) * 0.01f;
  EscribirCVar(mem, 0x834BC2D8u, 3);                                                               // rs_enable (both)
  EscribirCVarFloat(mem, 0x834BC32Cu, escala);                                                     // rs_forceFractionX
  EscribirCVarFloat(mem, 0x834BC37Cu, escala);                                                     // rs_forceFractionY
  EscribirCVar(mem, 0x834B8520u, std::clamp(REXCVAR_GET(wtno_resolucion_sombras), 256, 768));      // r_dimShadowResolutionCap
  EscribirCVarFloat(mem, 0x8349DAA4u, float(std::clamp(REXCVAR_GET(wtno_distancia_lod), 50, 100)) * 0.01f);  // r_distanceScaleLOD

  // Live graphics options (only Xbox 360 stock-enabled passes; never enable unallocated PC-only passes).
  EscribirCVar(mem, 0x834B6950u, REXCVAR_GET(wtno_sombras) ? 0 : 1);               // r_skipShadows
  EscribirCVar(mem, 0x834B6CC0u, REXCVAR_GET(wtno_sombras_tenues) ? 0 : 1);        // r_skipDimShadows
  EscribirCVar(mem, 0x834BBCA0u, REXCVAR_GET(wtno_iluminacion_dinamica) ? 0 : 1);  // r_skipDynamicLighting
  EscribirCVar(mem, 0x834B7AD0u, REXCVAR_GET(wtno_luces_mezcla) ? 0 : 1);          // r_skipBlendLights
  EscribirCVar(mem, 0x8349E130u, REXCVAR_GET(wtno_particulas) ? 0 : 1);            // r_skipParticles
  EscribirCVar(mem, 0x8349E3D0u, REXCVAR_GET(wtno_decals) ? 0 : 1);                // r_skipDecals
  EscribirCVar(mem, 0x834B6F40u, REXCVAR_GET(wtno_niebla) ? 0 : 1);                // r_skipFog
  EscribirCVar(mem, 0x834B6FE0u, REXCVAR_GET(wtno_destellos) ? 0 : 1);             // r_skipAdaptiveGlare
  EscribirCVar(mem, 0x834B97D0u, REXCVAR_GET(wtno_destellos) ? 0 : 1);             // r_skipEmissiveGlare
  EscribirCVar(mem, 0x8349D4B0u, REXCVAR_GET(wtno_destellos) ? 0 : 1);             // r_skipFlares
  EscribirCVar(mem, 0x834B6E00u, REXCVAR_GET(wtno_distorsion) ? 0 : 1);            // r_skipDistortionSurfaces
  EscribirCVar(mem, 0x83498510u, REXCVAR_GET(wtno_detalle) ? 0 : 1);               // r_skipDetail
  EscribirCVar(mem, 0x83498270u, REXCVAR_GET(wtno_tela) ? 0 : 1);                  // r_skipCloth
  // Capture the guest engine's true stock defaults before applying any 3D gameplay throttles, so boot,
  // Main Menu, and level loading screens stay untouched and never stall audio/VT initialization.
  static bool g_stock_capturado = false;
  static bool g_3d_aplicado = false;
  static int32_t g_stock_vt_ppf = 16;
  static int32_t g_stock_voces = 48;
  static int32_t g_stock_reverb = 1;
  static int32_t g_stock_jobs = 4;
  if (!g_stock_capturado && !en_escena_3d) {
    g_stock_vt_ppf = LeerCVar(mem, 0x834C8E80u);
    g_stock_voces = LeerCVar(mem, 0x834D4F00u);
    g_stock_reverb = LeerCVar(mem, 0x834D54A0u);
    g_stock_jobs = LeerCVar(mem, 0x835161B8u);
    g_stock_capturado = true;
    REXLOG_INFO("wtno: stock guest CVars captured: vt_maxPPF={}, s_maxEmitterChannels={}, s_reverb={}, jobs_numThreads={}",
                g_stock_vt_ppf, g_stock_voces, g_stock_reverb, g_stock_jobs);
  }
  if (en_escena_3d) {
    g_3d_aplicado = true;
    if (const int32_t hilos = REXCVAR_GET(wtno_job_threads); hilos > 0) {
      EscribirCVarConFlag(mem, 0x83516198u, hilos);                                       // jobs_numThreads
    }
    if (REXCVAR_GET(wtno_limit_vt)) {
      const int32_t pages = std::clamp(REXCVAR_GET(wtno_vt_max_ppf), 1, 16);
      EscribirCVar(mem, 0x834C8E80u, pages);                                              // vt_maxPPF
      EscribirCVarFloat(mem, 0x834C8E84u, static_cast<float>(pages));
    } else if (g_stock_capturado) {
      EscribirCVar(mem, 0x834C8E80u, g_stock_vt_ppf);
      EscribirCVarFloat(mem, 0x834C8E84u, static_cast<float>(g_stock_vt_ppf));
    }
    const int32_t voces = std::clamp(REXCVAR_GET(wtno_max_voces), 12, 1024);
    EscribirCVar(mem, 0x834D4F00u, voces);                                                // s_maxEmitterChannels
    EscribirCVarFloat(mem, 0x834D4F04u, static_cast<float>(voces));
    const int32_t reverb = REXCVAR_GET(wtno_audio_reverb) ? (g_stock_reverb ? g_stock_reverb : 1) : 0;
    EscribirCVar(mem, 0x834D54A0u, reverb);                                               // s_reverb
    EscribirCVarFloat(mem, 0x834D54A4u, static_cast<float>(reverb));
  } else if (g_3d_aplicado && g_stock_capturado) {
    // Restore exact captured stock values when leaving 3D gameplay (e.g. next level load or return to menu).
    g_3d_aplicado = false;
    EscribirCVarConFlag(mem, 0x83516198u, g_stock_jobs);
    EscribirCVar(mem, 0x834C8E80u, g_stock_vt_ppf);
    EscribirCVarFloat(mem, 0x834C8E84u, static_cast<float>(g_stock_vt_ppf));
    EscribirCVar(mem, 0x834D4F00u, g_stock_voces);
    EscribirCVarFloat(mem, 0x834D4F04u, static_cast<float>(g_stock_voces));
    EscribirCVar(mem, 0x834D54A0u, g_stock_reverb);
    EscribirCVarFloat(mem, 0x834D54A4u, static_cast<float>(g_stock_reverb));
  }
}

void MostrarAviso(std::vector<std::string> lineas, uint32_t segundos) {
  Estado& e = ElEstado();
  std::lock_guard<std::mutex> cerrojo(e.candado);
  if (e.abierto) return;
  e.aviso_fin = std::chrono::steady_clock::now() + std::chrono::seconds(segundos);
  e.aviso_activo.store(true, std::memory_order_release);
  rex::ui::FijarSuperposicion(std::move(lineas));
}

void ActualizarAviso() {
  Estado& e = ElEstado();
  if (!e.aviso_activo.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> cerrojo(e.candado);
  if (!e.aviso_activo.load(std::memory_order_relaxed)) return;
  if (std::chrono::steady_clock::now() < e.aviso_fin) return;
  e.aviso_activo.store(false, std::memory_order_release);
  if (!e.abierto) rex::ui::FijarSuperposicion({});
}

rex::x360::RenderHooks& Hooks() {
  static Ganchos ganchos;
  return ganchos;
}

}  // namespace wtno::menu
