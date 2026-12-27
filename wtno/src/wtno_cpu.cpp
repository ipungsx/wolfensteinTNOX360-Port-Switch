// wtno - the recompiled code's "interrupts off" regions and the first lines of the log.
// From ds2-nx's ds2_cpu.cpp, without its EA-engine hooks (Condemned is LithTech; its hooks will come from profiling).

#include "wtno_pch.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include "wtno_cpu.h"

#if defined(__SWITCH__)
#include <switch.h>
#endif

REXCVAR_DECLARE(bool, switch_atajos_depuracion);  // the SDK's ZL + ZR shortcuts

REXCVAR_DEFINE_BOOL(wtno_msr_cerrojo_global, false, "WTNO",
                    "mtmsrd regions of the recompiled code as one process-wide mutex, as the codegen makes them. "
                    "false = per-thread state (the atomics are already compare-and-swap)");

namespace wtno::cpu {

void Configurar() {
#if !WTNO_DEPURACION
  if (REXCVAR_GET(switch_atajos_depuracion)) {
    REXCVAR_SET(switch_atajos_depuracion, false);
    REXLOG_INFO("[cpu] switch_atajos_depuracion ignored: release build (FPS counter only)");
  }
#endif
  ppc_msr_cerrojo_global_() = REXCVAR_GET(wtno_msr_cerrojo_global);
  REXLOG_INFO("[cpu] mtmsrd regions: {}", ppc_msr_cerrojo_global_() ? "global mutex (codegen)" : "per thread");
}

void InformarSistema() {
#if defined(__SWITCH__)
  const u32 hos = hosversionGet();
  const bool aplicacion = appletGetAppletType() == AppletType_Application;
  REXLOG_INFO("wtno-nx {} (commit {}), firmware {}.{}.{}{}, {}, {}", WTNO_VERSION, WTNO_COMMIT, HOSVER_MAJOR(hos),
              HOSVER_MINOR(hos), HOSVER_MICRO(hos), hosversionIsAtmosphere() ? " (Atmosphere)" : "",
              aplicacion ? "title takeover" : "APPLET MODE",
              appletGetOperationMode() == AppletOperationMode_Handheld ? "handheld" : "docked");
  if (!aplicacion) {
    REXLOG_WARN("wtno-nx: started as an applet (from the album?): not enough memory. Start any game while "
                "holding R and open the Homebrew Menu from there");
  }
#else
  REXLOG_INFO("wtno-nx {} (commit {})", WTNO_VERSION, WTNO_COMMIT);
#endif
}

}  // namespace wtno::cpu

// The PCH declares the check hook of patch_local_regs.py; that pass is off in this port for now.
extern "C" void wtno_regcheck_fail(const char*, const char*, int, const char*, const uint64_t*, const PPCContext*) {}

// D3D GPU ring spin-wait (sub_82E8FC50): on Xbox 360 this loops 32x db16cyc (simde_mm_pause -> 1-cycle ARM64 yield)
// and returns 1 while waiting for the GPU ring read pointer to advance, burning 13-100% of a Switch CPU core.
// Run the exact original function, then yield/sleep cooperatively when it asks the caller to keep spinning.
REX_EXTERN(__imp__sub_82E8FC50);
extern "C" REX_FUNC(sub_82E8FC50) {
  const u32 wait_struct = ctx.r3.u32;
  __imp__sub_82E8FC50(ctx, base);
  static thread_local uint32_t g_spin_streak = 0;
  static thread_local u32 g_last_pos = 0;
  if (ctx.r3.s32 == 0) {
    g_spin_streak = 0;
    return;
  }
  const u32 cur_pos = wait_struct ? REX_LOAD_U32(wait_struct + 8) : 0;
  if (cur_pos != g_last_pos) {
    g_last_pos = cur_pos;
    g_spin_streak = 0;
  }
  const uint32_t n = ++g_spin_streak;
#if defined(__SWITCH__)
  if (n <= 2) {
    svcSleepThread(0);
  } else if (n <= 16) {
    svcSleepThread(50000);
  } else {
    svcSleepThread(150000);
  }
#endif
}

