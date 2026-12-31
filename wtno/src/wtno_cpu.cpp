// wtno - the recompiled code's "interrupts off" regions and the first lines of the log.
// From ds2-nx's ds2_cpu.cpp, without its EA-engine hooks (Condemned is LithTech; its hooks will come from profiling).

#include "wtno_pch.h"

#include <bit>
#include <cmath>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "wtno_cpu.h"

#if defined(__SWITCH__)
#include <switch.h>
#endif
#if defined(__aarch64__)
#include <arm_neon.h>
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

#if defined(__SWITCH__)
namespace wtno::vmx {

// Only for sustained, side-effect-free lwz/cmpwi/branch loops. The kernel
// checks the word again before blocking. Guest stores do not signal the
// kernel, so always request a short timeout and re-read on every return.
void WaitOnWord(const void* ptr, uint32_t observed) {
  if ((reinterpret_cast<uintptr_t>(ptr) & 3) || ppc_msr_cerrojo_global_() ||
      ppc_msr_profundidad_()) return;
  const auto native = std::bit_cast<int32_t>(__builtin_bswap32(observed));
  (void)svcWaitForAddress(const_cast<void*>(ptr), ArbitrationType_WaitIfEqual, native, 10000);
}

// Called every 256 empty Xenon delay hints. A second burst within 100 us
// is a sustained poll. Let another runnable worker use the rest of this
// time slice. The guest retains every load, branch and exit condition.
void YieldIfPolling() {
  static thread_local uint64_t last = 0;
  const uint64_t now = armGetSystemTick();
  const bool polling = last && now - last < armGetSystemTickFreq() / 10000;
  last = now;
  if (polling && !ppc_msr_cerrojo_global_() && !ppc_msr_profundidad_()) {
    svcSleepThread(0);
  }
}

}  // namespace wtno::vmx
#endif

// D3D GPU ring spin-wait (sub_82E8FC50): on Xbox 360 this loops 32x db16cyc (simde_mm_pause -> 1-cycle ARM64 yield)
// and returns 1 while waiting for the GPU ring read pointer to advance, burning 13-100% of a Switch CPU core.
// Run the exact original function, then yield/sleep cooperatively when it asks the caller to keep spinning.
REX_EXTERN(__imp__sub_82E8FC50);
extern "C" REX_FUNC(sub_82E8FC50) {
#if defined(__SWITCH__)
  // Main game/render-submitting thread runs at 0x3B (same as the 4 background VT transcode workers),
  // which lets VT workers preempt frame submission and create 28-37 ms GPU idle gaps.
  // Raise it once to 0x34: still below XMA Decoder (0x2B), GPU ring (0x2C), and XAudio2 (0x2E).
  static thread_local bool g_main_prio_raised = false;
  if (!g_main_prio_raised) {
    g_main_prio_raised = true;
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x34);
  }
#endif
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

namespace {

inline float LoadBeF32(const uint8_t* base, uint32_t addr) {
  uint32_t u;
  std::memcpy(&u, base + addr, sizeof(u));
  return std::bit_cast<float>(__builtin_bswap32(u));
}

inline float LoadBeI16ToF32(const uint8_t* base, uint32_t addr) {
  uint16_t u;
  std::memcpy(&u, base + addr, sizeof(u));
  return static_cast<float>(static_cast<int16_t>(__builtin_bswap16(u))) * (1.0f / 32768.0f);
}

inline void StoreBeF32(uint8_t* base, uint32_t addr, float v) {
  const uint32_t u = __builtin_bswap32(std::bit_cast<uint32_t>(v));
  std::memcpy(base + addr, &u, sizeof(u));
}

inline float SvfStep(uint32_t type, float x, float f, float one_minus_f, float q, float& lp, float& bp) {
  if (type <= 3) {
    const float hp = (x - lp) - q * bp;
    bp = std::fmaf(hp, f, bp);
    lp = std::fmaf(bp, f, lp);
    switch (type) {
      case 0: return lp;
      case 1: return bp;
      case 2: return hp;
      default: return lp + hp;
    }
  }
  lp = std::fmaf(x, f, one_minus_f * lp);
  return type == 4 ? lp : (x - lp);
}

}  // namespace

// Native ARM64 XAudio2 mono SVF / 1-pole filter (sub_82F73B00).
REX_EXTERN(__imp__sub_82F73B00);
extern "C" REX_FUNC(sub_82F73B00) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t type = REX_LOAD_U32(p + 24);
  const uint32_t n = REX_LOAD_U32(p + 16);
  if (type > 5 || n == 0) {
    return;
  }
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t lp_addr = REX_LOAD_U32(p + 8);
  const uint32_t bp_addr = REX_LOAD_U32(p + 12);
  const float f = LoadBeF32(base, p + 28);
  const float q = LoadBeF32(base, p + 32);
  const float one_minus_f = 1.0f - f;
  float lp = LoadBeF32(base, lp_addr);
  float bp = LoadBeF32(base, bp_addr);
  for (uint32_t i = 0; i < n; ++i, src += 4, dst += 4) {
    const float out = SvfStep(type, LoadBeF32(base, src), f, one_minus_f, q, lp, bp);
    StoreBeF32(base, dst, out);
  }
  StoreBeF32(base, lp_addr, lp);
  StoreBeF32(base, bp_addr, bp);
}

// Native ARM64 XAudio2 stereo SVF / 1-pole filter (sub_82F73D10).
REX_EXTERN(__imp__sub_82F73D10);
extern "C" REX_FUNC(sub_82F73D10) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t type = REX_LOAD_U32(p + 24);
  const uint32_t n = REX_LOAD_U32(p + 16);
  if (type > 5 || n == 0) {
    return;
  }
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t lp_addr = REX_LOAD_U32(p + 8);
  const uint32_t bp_addr = REX_LOAD_U32(p + 12);
  const float f = LoadBeF32(base, p + 28);
  const float q = LoadBeF32(base, p + 32);
  const float one_minus_f = 1.0f - f;
  float lp0 = LoadBeF32(base, lp_addr);
  float lp1 = LoadBeF32(base, lp_addr + 4);
  float bp0 = LoadBeF32(base, bp_addr);
  float bp1 = LoadBeF32(base, bp_addr + 4);
  const uint32_t pairs = ((n - 1) >> 1) + 1;
#if defined(__aarch64__)
  float32x2_t vlp = {lp0, lp1};
  float32x2_t vbp = {bp0, bp1};
  const float32x2_t vf = vdup_n_f32(f);
  const float32x2_t v1mf = vdup_n_f32(one_minus_f);
  const float32x2_t vq = vdup_n_f32(q);
  if (type <= 3) {
    for (uint32_t i = 0; i < pairs; ++i, src += 8, dst += 8) {
      const float32x2_t x = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + src)));
      const float32x2_t hp = vfms_f32(vsub_f32(x, vlp), vq, vbp);
      vbp = vfma_f32(vbp, hp, vf);
      vlp = vfma_f32(vlp, vbp, vf);
      float32x2_t out;
      if (type == 0) out = vlp;
      else if (type == 1) out = vbp;
      else if (type == 2) out = hp;
      else out = vadd_f32(vlp, hp);
      vst1_u8(base + dst, vrev32_u8(vreinterpret_u8_f32(out)));
    }
  } else {
    for (uint32_t i = 0; i < pairs; ++i, src += 8, dst += 8) {
      const float32x2_t x = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + src)));
      vlp = vfma_f32(vmul_f32(v1mf, vlp), x, vf);
      const float32x2_t out = (type == 4) ? vlp : vsub_f32(x, vlp);
      vst1_u8(base + dst, vrev32_u8(vreinterpret_u8_f32(out)));
    }
  }
  lp0 = vget_lane_f32(vlp, 0);
  lp1 = vget_lane_f32(vlp, 1);
  bp0 = vget_lane_f32(vbp, 0);
  bp1 = vget_lane_f32(vbp, 1);
#else
  for (uint32_t i = 0; i < pairs; ++i, src += 8, dst += 8) {
    const float out0 = SvfStep(type, LoadBeF32(base, src), f, one_minus_f, q, lp0, bp0);
    const float out1 = SvfStep(type, LoadBeF32(base, src + 4), f, one_minus_f, q, lp1, bp1);
    StoreBeF32(base, dst, out0);
    StoreBeF32(base, dst + 4, out1);
  }
#endif
  StoreBeF32(base, lp_addr, lp0);
  StoreBeF32(base, lp_addr + 4, lp1);
  StoreBeF32(base, bp_addr, bp0);
  StoreBeF32(base, bp_addr + 4, bp1);
}

// Native ARM64 XAudio2 multi-channel SVF / 1-pole filter (sub_82F737B0).
REX_EXTERN(__imp__sub_82F737B0);
extern "C" REX_FUNC(sub_82F737B0) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t type = REX_LOAD_U32(p + 24);
  const uint32_t channels = REX_LOAD_U32(p + 20);
  if (type > 5 || channels == 0 || channels > 8) {
    __imp__sub_82F737B0(ctx, base);
    return;
  }
  const uint32_t total = REX_LOAD_U32(p + 16);
  const uint32_t frames = total / channels;
  if (frames == 0) {
    return;
  }
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t lp_addr = REX_LOAD_U32(p + 8);
  const uint32_t bp_addr = REX_LOAD_U32(p + 12);
  const float f = LoadBeF32(base, p + 28);
  const float q = LoadBeF32(base, p + 32);
  const float one_minus_f = 1.0f - f;
  float lp[8], bp[8];
  for (uint32_t c = 0; c < channels; ++c) {
    lp[c] = LoadBeF32(base, lp_addr + c * 4);
    bp[c] = LoadBeF32(base, bp_addr + c * 4);
  }
  for (uint32_t fr = 0; fr < frames; ++fr) {
    for (uint32_t c = 0; c < channels; ++c, src += 4, dst += 4) {
      const float out = SvfStep(type, LoadBeF32(base, src), f, one_minus_f, q, lp[c], bp[c]);
      StoreBeF32(base, dst, out);
    }
  }
  for (uint32_t c = 0; c < channels; ++c) {
    StoreBeF32(base, lp_addr + c * 4, lp[c]);
    StoreBeF32(base, bp_addr + c * 4, bp[c]);
  }
}

// Native ARM64 XAudio2 volume matrix mixer (sub_82F60D98).
REX_EXTERN(__imp__sub_82F60D98);
extern "C" REX_FUNC(sub_82F60D98) {
  const uint32_t p = ctx.r3.u32;
  uint32_t in_ch = REX_LOAD_U32(p + 24);
  uint32_t out_ch = REX_LOAD_U32(p + 28);
  if (REX_LOAD_U32(p + 36) != 0) {
    in_ch = 1;
    out_ch = 1;
  }
  if (in_ch == 0 || in_ch > 8 || out_ch > 8) {
    __imp__sub_82F60D98(ctx, base);
    return;
  }
  const uint32_t total_in = REX_LOAD_U32(p + 20);
  const uint32_t frames = total_in / in_ch;
  if (frames == 0 || out_ch == 0) {
    return;
  }
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  const bool accum = REX_LOAD_U32(p + 32) != 0;
  const uint32_t mat_len = in_ch * out_ch;
  float mat[64];
  for (uint32_t k = 0; k < mat_len; ++k) {
    mat[k] = LoadBeF32(base, mat_addr + k * 4);
  }
  float dmat[64];
  if (dmat_addr) {
    for (uint32_t k = 0; k < mat_len; ++k) {
      dmat[k] = LoadBeF32(base, dmat_addr + k * 4);
    }
  }

  uint32_t first_frame = 0;
#if defined(__aarch64__)
  const uint64_t src_end = uint64_t(src) + uint64_t(total_in) * 4;
  const uint64_t dst_end = uint64_t(dst) + uint64_t(frames) * out_ch * 4;
  const bool linear = src_end <= (1ull << 32) && dst_end <= (1ull << 32);
  // Mix a whole 5.1 frame as four plus two lanes. Keep the frame loop
  // sequential for in-place buffers. Deinterleave stereo coefficients once
  // per voice, including ramps, instead of loading each row per sample.
  auto surround = [&]<bool Stereo, bool Ramp, bool Add>() {
    struct Gains {
      float32x4_t front;
      float32x2_t rear;
    };
    Gains left{}, right{}, dl{}, dr{};
    auto load = [](const float* values, Gains& l, Gains& r) {
      if constexpr (Stereo) {
        const auto a = vld2q_f32(values);
        const auto b = vld2_f32(values + 8);
        l = {a.val[0], b.val[0]};
        r = {a.val[1], b.val[1]};
      } else {
        l = {vld1q_f32(values), vld1_f32(values + 4)};
      }
    };
    load(mat, left, right);
    if constexpr (Ramp) load(dmat, dl, dr);
    for (uint32_t fr = 0; fr < frames; ++fr, src += Stereo ? 8 : 4, dst += 24) {
      auto gain = [fr](Gains g, Gains d) {
        if constexpr (Ramp) {
          g.front = vfmaq_n_f32(g.front, d.front, float(fr));
          g.rear = vfma_n_f32(g.rear, d.rear, float(fr));
        }
        return g;
      };
      const float x = LoadBeF32(base, src);
      const Gains l = gain(left, dl);
      auto a = vmulq_n_f32(l.front, x);
      auto b = vmul_n_f32(l.rear, x);
      if constexpr (Stereo) {
        const float y = LoadBeF32(base, src + 4);
        const Gains r = gain(right, dr);
        a = vfmaq_n_f32(a, r.front, y);
        b = vfma_n_f32(b, r.rear, y);
      }
      if constexpr (Add) {
        // Preserve rounding before accumulation, even with FP contraction.
        asm("" : "+w"(a), "+w"(b));
        a = vaddq_f32(a, vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst))));
        b = vadd_f32(b, vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + dst + 16))));
      }
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(a)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(b)));
    }
  };
  if (out_ch == 6 && in_ch <= 2 && linear) {
    auto select = [&]<bool Stereo, bool Ramp>() {
      if (accum) surround.template operator()<Stereo, Ramp, true>();
      else surround.template operator()<Stereo, Ramp, false>();
    };
    if (in_ch == 1) {
      if (dmat_addr) select.operator()<false, true>();
      else select.operator()<false, false>();
    } else {
      if (dmat_addr) select.operator()<true, true>();
      else select.operator()<true, false>();
    }
    return;
  }
  // Four frames at a time only when a write cannot feed a later input.
  // The regular loop handles the final 0..3 frames, with absolute ramp indices.
  if (linear && in_ch <= 2 && out_ch <= 2 && frames >= 4 && !((src | dst) & 3) &&
      (dst_end <= src || src_end <= dst || (src == dst && in_ch >= out_ch))) {
    auto four = [&]<unsigned Inputs, unsigned Outputs, bool Ramp>() {
      float32x4_t g[Inputs * Outputs], dg[Inputs * Outputs];
      for (unsigned k = 0; k < Inputs * Outputs; ++k) {
        g[k] = vdupq_n_f32(mat[k]);
        if constexpr (Ramp) dg[k] = vdupq_n_f32(dmat[k]);
      }
      auto swap = [](uint32x4_t x) {
        return vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(x)));
      };
      auto encode = [](float32x4_t x) {
        return vreinterpretq_u32_u8(vrev32q_u8(vreinterpretq_u8_f32(x)));
      };
      auto load = [&](uint32_t addr, float32x4_t& l, float32x4_t& r, bool stereo) {
        if (stereo) {
          auto v = vld2q_u32(reinterpret_cast<const uint32_t*>(base + addr));
          l = swap(v.val[0]);
          r = swap(v.val[1]);
        } else {
          l = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + addr)));
        }
      };
      for (; first_frame + 4 <= frames; first_frame += 4, src += Inputs * 16, dst += Outputs * 16) {
        float32x4_t l{}, r{}, dl{}, dr{};
        load(src, l, r, Inputs == 2);
        if (accum) load(dst, dl, dr, Outputs == 2);
        auto gain = [&](unsigned k) {
          if constexpr (Ramp) {
            constexpr uint32x4_t lanes = {0, 1, 2, 3};
            auto index = vcvtq_f32_u32(vaddq_u32(vdupq_n_u32(first_frame), lanes));
            return vfmaq_f32(g[k], dg[k], index);
          } else {
            return g[k];
          }
        };
        auto channel = [&](unsigned row, float32x4_t previous) {
          auto sum = vmulq_f32(gain(row), l);
          if constexpr (Inputs == 2) sum = vfmaq_f32(sum, r, gain(row + 1));
          if (!accum) return sum;
          asm("" : "+w"(sum));  // Match the scalar product's rounding before accumulation.
          return vaddq_f32(sum, previous);
        };
        const auto left = encode(channel(0, dl));
        if constexpr (Outputs == 2) {
          const uint32x4x2_t out = {{left, encode(channel(Inputs, dr))}};
          vst2q_u32(reinterpret_cast<uint32_t*>(base + dst), out);
        } else {
          vst1q_u8(base + dst, vreinterpretq_u8_u32(left));
        }
      }
    };
    auto select = [&]<unsigned I, unsigned O>() {
      if (dmat_addr) four.template operator()<I, O, true>();
      else four.template operator()<I, O, false>();
    };
    if (in_ch == 1 && out_ch == 1) select.operator()<1, 1>();
    else if (in_ch == 1) select.operator()<1, 2>();
    else if (out_ch == 1) select.operator()<2, 1>();
    else select.operator()<2, 2>();
    if (first_frame == frames) return;
  }
#endif

  // Give the compiler fixed loop bounds for common 5.1 routes.
  // Preserve the original sample order, FMA order and in-place reads.
  auto mix = [&]<uint32_t Inputs, uint32_t Outputs, bool Ramp>() {
    const uint32_t inputs = Inputs ? Inputs : in_ch;
    const uint32_t outputs = Outputs ? Outputs : out_ch;
    for (uint32_t fr = first_frame; fr < frames; ++fr, src += inputs * 4, dst += outputs * 4) {
      float in_s[8];
      for (uint32_t i = 0; i < inputs; ++i) {
        in_s[i] = LoadBeF32(base, src + i * 4);
      }
      auto gain = [&](uint32_t k) {
        if constexpr (Ramp) return std::fmaf(dmat[k], float(fr), mat[k]);
        return mat[k];
      };
      for (uint32_t o = 0; o < outputs; ++o) {
        const uint32_t row = o * inputs;
        float sum = gain(row) * in_s[0];
        // A specialized mono row has no intervening loop. Round the
        // product before adding the previous output, as in the generic mixer.
        if constexpr (Inputs == 1) {
#if __has_builtin(__builtin_assoc_barrier)
          sum = __builtin_assoc_barrier(sum);
#else
          volatile float rounded = sum;
          sum = rounded;
#endif
        }
        for (uint32_t i = 1; i < inputs; ++i) {
          sum = std::fmaf(in_s[i], gain(row + i), sum);
        }
        if (accum) sum += LoadBeF32(base, dst + o * 4);
        StoreBeF32(base, dst + o * 4, sum);
      }
    }
  };
  auto dispatch = [&]<uint32_t Inputs, uint32_t Outputs>() {
    if (dmat_addr) mix.template operator()<Inputs, Outputs, true>();
    else mix.template operator()<Inputs, Outputs, false>();
  };
  if (out_ch == 6 && in_ch == 1) dispatch.operator()<1, 6>();
  else if (out_ch == 6 && in_ch == 2) dispatch.operator()<2, 6>();
  else if (out_ch == 2 && in_ch == 6) dispatch.operator()<6, 2>();
  else if (out_ch == 6 && in_ch == 6) dispatch.operator()<6, 6>();
  else dispatch.operator()<0, 0>();
}

// Native ARM64 NEON XAudio2 diagonal volume matrix mixer (sub_82F62C70).
REX_EXTERN(__imp__sub_82F62C70);
extern "C" REX_FUNC(sub_82F62C70) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t total = REX_LOAD_U32(p + 20);
  if (total == 0) {
    return;
  }
  const uint32_t in_ch = REX_LOAD_U32(p + 24);
  const bool same_gain = REX_LOAD_U32(p + 36) != 0;
  if (!same_gain && in_ch != 1 && in_ch != 2 && in_ch != 4) {
    __imp__sub_82F62C70(ctx, base);
    return;
  }
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  const bool accum = REX_LOAD_U32(p + 32) != 0;

  float g[4], dg[4];
  if (same_gain || in_ch == 1) {
    const float g0 = LoadBeF32(base, mat_addr);
    const float d0 = dmat_addr ? LoadBeF32(base, dmat_addr) : 0.0f;
    g[0] = g0;
    g[1] = g0 + d0;
    g[2] = g0 + 2.0f * d0;
    g[3] = g0 + 3.0f * d0;
    dg[0] = dg[1] = dg[2] = dg[3] = 4.0f * d0;
  } else if (in_ch == 2) {
    const float g0 = LoadBeF32(base, mat_addr);
    const float g1 = LoadBeF32(base, mat_addr + 12);
    const float d0 = dmat_addr ? LoadBeF32(base, dmat_addr) : 0.0f;
    const float d1 = dmat_addr ? LoadBeF32(base, dmat_addr + 12) : 0.0f;
    g[0] = g0;
    g[1] = g1;
    g[2] = g0 + d0;
    g[3] = g1 + d1;
    dg[0] = dg[2] = 2.0f * d0;
    dg[1] = dg[3] = 2.0f * d1;
  } else {
    g[0] = LoadBeF32(base, mat_addr);
    g[1] = LoadBeF32(base, mat_addr + 20);
    g[2] = LoadBeF32(base, mat_addr + 40);
    g[3] = LoadBeF32(base, mat_addr + 60);
    if (dmat_addr) {
      dg[0] = LoadBeF32(base, dmat_addr);
      dg[1] = LoadBeF32(base, dmat_addr + 20);
      dg[2] = LoadBeF32(base, dmat_addr + 40);
      dg[3] = LoadBeF32(base, dmat_addr + 60);
    } else {
      dg[0] = dg[1] = dg[2] = dg[3] = 0.0f;
    }
  }

  uint32_t i = 0;
#if defined(__aarch64__)
  float32x4_t vg = vld1q_f32(g);
  const float32x4_t vdg = vld1q_f32(dg);
  if (accum) {
    for (; i + 4 <= total; i += 4, src += 16, dst += 16) {
      const float32x4_t s = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + src)));
      const float32x4_t d = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst)));
      const float32x4_t out = vfmaq_f32(d, s, vg);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out)));
      vg = vaddq_f32(vg, vdg);
    }
  } else {
    for (; i + 4 <= total; i += 4, src += 16, dst += 16) {
      const float32x4_t s = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + src)));
      const float32x4_t out = vmulq_f32(s, vg);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out)));
      vg = vaddq_f32(vg, vdg);
    }
  }
  vst1q_f32(g, vg);
#else
  for (; i + 4 <= total; i += 4, src += 16, dst += 16) {
    for (uint32_t lane = 0; lane < 4; ++lane) {
      float out = LoadBeF32(base, src + lane * 4) * g[lane];
      if (accum) {
        out += LoadBeF32(base, dst + lane * 4);
      }
      StoreBeF32(base, dst + lane * 4, out);
      g[lane] += dg[lane];
    }
  }
#endif
  for (uint32_t lane = 0; i < total; ++i, ++lane, src += 4, dst += 4) {
    float out = LoadBeF32(base, src) * g[lane];
    if (accum) {
      out += LoadBeF32(base, dst);
    }
    StoreBeF32(base, dst, out);
  }
}

// Native ARM64 XAudio2 combined 1-pole LP filter + 1->1 volume mixer (sub_82F74078).
REX_EXTERN(__imp__sub_82F74078);
extern "C" REX_FUNC(sub_82F74078) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t flt = ctx.r4.u32;
  const uint32_t total = REX_LOAD_U32(p + 20);
  if (total == 0) {
    return;
  }
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  const bool accum = REX_LOAD_U32(p + 32) != 0;
  const uint32_t lp_addr = REX_LOAD_U32(flt + 8);
  const float f = LoadBeF32(base, flt + 28);
  const float one_minus_f = 1.0f - f;
  float lp = LoadBeF32(base, lp_addr);
  float g = LoadBeF32(base, mat_addr);
  const float dg = dmat_addr ? LoadBeF32(base, dmat_addr) : 0.0f;

  if (accum) {
    for (uint32_t i = 0; i < total; ++i, src += 4, dst += 4) {
      lp = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp);
      StoreBeF32(base, dst, std::fmaf(lp, g, LoadBeF32(base, dst)));
      g += dg;
    }
  } else {
    for (uint32_t i = 0; i < total; ++i, src += 4, dst += 4) {
      lp = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp);
      StoreBeF32(base, dst, lp * g);
      g += dg;
    }
  }
  StoreBeF32(base, lp_addr, lp);
}

// Native ARM64 NEON XAudio2 combined 1-pole LP filter + 1->6 (5.1) volume mixer (sub_82F74710).
REX_EXTERN(__imp__sub_82F74710);
extern "C" REX_FUNC(sub_82F74710) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t flt = ctx.r4.u32;
  const uint32_t frames = REX_LOAD_U32(p + 20);
  if (frames == 0) {
    return;
  }
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  const bool accum = REX_LOAD_U32(p + 32) != 0;
  const uint32_t lp_addr = REX_LOAD_U32(flt + 8);
  const float f = LoadBeF32(base, flt + 28);
  const float one_minus_f = 1.0f - f;
  float lp = LoadBeF32(base, lp_addr);

  float g[6], dg[6];
  for (uint32_t o = 0; o < 6; ++o) {
    g[o] = LoadBeF32(base, mat_addr + o * 4);
    dg[o] = dmat_addr ? LoadBeF32(base, dmat_addr + o * 4) : 0.0f;
  }

#if defined(__aarch64__)
  float32x4_t vg0 = vld1q_f32(g);
  float32x2_t vg1 = vld1_f32(g + 4);
  const float32x4_t vdg0 = vld1q_f32(dg);
  const float32x2_t vdg1 = vld1_f32(dg + 4);
  if (accum) {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 24) {
      lp = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp);
      const float32x4_t d0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst)));
      const float32x2_t d1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + dst + 16)));
      const float32x4_t out0 = vfmaq_n_f32(d0, vg0, lp);
      const float32x2_t out1 = vfma_n_f32(d1, vg1, lp);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
      vg0 = vaddq_f32(vg0, vdg0);
      vg1 = vadd_f32(vg1, vdg1);
    }
  } else {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 24) {
      lp = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp);
      const float32x4_t out0 = vmulq_n_f32(vg0, lp);
      const float32x2_t out1 = vmul_n_f32(vg1, lp);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
      vg0 = vaddq_f32(vg0, vdg0);
      vg1 = vadd_f32(vg1, vdg1);
    }
  }
#else
  for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 24) {
    lp = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp);
    for (uint32_t o = 0; o < 6; ++o) {
      float out = lp * g[o];
      if (accum) out += LoadBeF32(base, dst + o * 4);
      StoreBeF32(base, dst + o * 4, out);
      g[o] += dg[o];
    }
  }
#endif
  StoreBeF32(base, lp_addr, lp);
}

// Native ARM64 NEON XAudio2 combined 1-pole LP filter + 2->6 (stereo to 5.1) volume mixer (sub_82F74BC0).
REX_EXTERN(__imp__sub_82F74BC0);
extern "C" REX_FUNC(sub_82F74BC0) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t flt = ctx.r4.u32;
  const uint32_t total_in = REX_LOAD_U32(p + 20);
  const uint32_t frames = total_in >> 1;
  if (frames == 0) {
    return;
  }
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  const bool accum = REX_LOAD_U32(p + 32) != 0;
  const uint32_t lp_addr = REX_LOAD_U32(flt + 8);
  const float f = LoadBeF32(base, flt + 28);
  const float one_minus_f = 1.0f - f;
  float lp0 = LoadBeF32(base, lp_addr);
  float lp1 = LoadBeF32(base, lp_addr + 4);

  float gL[6], gR[6], dgL[6], dgR[6];
  for (uint32_t o = 0; o < 6; ++o) {
    gL[o] = LoadBeF32(base, mat_addr + o * 8);
    gR[o] = LoadBeF32(base, mat_addr + o * 8 + 4);
    if (dmat_addr) {
      dgL[o] = LoadBeF32(base, dmat_addr + o * 8);
      dgR[o] = LoadBeF32(base, dmat_addr + o * 8 + 4);
    } else {
      dgL[o] = 0.0f;
      dgR[o] = 0.0f;
    }
  }

#if defined(__aarch64__)
  float32x2_t vlp = {lp0, lp1};
  const float32x2_t vf = vdup_n_f32(f);
  const float32x2_t v1mf = vdup_n_f32(one_minus_f);
  float32x4_t vgL0 = vld1q_f32(gL), vgR0 = vld1q_f32(gR);
  float32x2_t vgL1 = vld1_f32(gL + 4), vgR1 = vld1_f32(gR + 4);
  const float32x4_t vdgL0 = vld1q_f32(dgL), vdgR0 = vld1q_f32(dgR);
  const float32x2_t vdgL1 = vld1_f32(dgL + 4), vdgR1 = vld1_f32(dgR + 4);
  if (accum) {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 8, dst += 24) {
      const float32x2_t x = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + src)));
      vlp = vfma_f32(vmul_f32(v1mf, vlp), x, vf);
      const float s0 = vget_lane_f32(vlp, 0);
      const float s1 = vget_lane_f32(vlp, 1);
      const float32x4_t d0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst)));
      const float32x2_t d1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + dst + 16)));
      const float32x4_t out0 = vfmaq_n_f32(vfmaq_n_f32(d0, vgL0, s0), vgR0, s1);
      const float32x2_t out1 = vfma_n_f32(vfma_n_f32(d1, vgL1, s0), vgR1, s1);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
      vgL0 = vaddq_f32(vgL0, vdgL0);
      vgR0 = vaddq_f32(vgR0, vdgR0);
      vgL1 = vadd_f32(vgL1, vdgL1);
      vgR1 = vadd_f32(vgR1, vdgR1);
    }
  } else {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 8, dst += 24) {
      const float32x2_t x = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + src)));
      vlp = vfma_f32(vmul_f32(v1mf, vlp), x, vf);
      const float s0 = vget_lane_f32(vlp, 0);
      const float s1 = vget_lane_f32(vlp, 1);
      const float32x4_t out0 = vfmaq_n_f32(vmulq_n_f32(vgL0, s0), vgR0, s1);
      const float32x2_t out1 = vfma_n_f32(vmul_n_f32(vgL1, s0), vgR1, s1);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
      vgL0 = vaddq_f32(vgL0, vdgL0);
      vgR0 = vaddq_f32(vgR0, vdgR0);
      vgL1 = vadd_f32(vgL1, vdgL1);
      vgR1 = vadd_f32(vgR1, vdgR1);
    }
  }
  lp0 = vget_lane_f32(vlp, 0);
  lp1 = vget_lane_f32(vlp, 1);
#else
  for (uint32_t fr = 0; fr < frames; ++fr, src += 8, dst += 24) {
    lp0 = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp0);
    lp1 = std::fmaf(LoadBeF32(base, src + 4), f, one_minus_f * lp1);
    for (uint32_t o = 0; o < 6; ++o) {
      float out = std::fmaf(lp1, gR[o], lp0 * gL[o]);
      if (accum) out += LoadBeF32(base, dst + o * 4);
      StoreBeF32(base, dst + o * 4, out);
      gL[o] += dgL[o];
      gR[o] += dgR[o];
    }
  }
#endif
  StoreBeF32(base, lp_addr, lp0);
  StoreBeF32(base, lp_addr + 4, lp1);
}

// Native ARM64 NEON XAudio2 float 1->2 (mono to stereo) volume matrix mixer (sub_82F62280).
REX_EXTERN(__imp__sub_82F62280);
extern "C" REX_FUNC(sub_82F62280) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t frames = REX_LOAD_U32(p + 20);
  if (frames == 0) return;
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  if (!src || !dst || !mat_addr || frames > 65536u) {
    __imp__sub_82F62280(ctx, base);
    return;
  }
  const bool accum = REX_LOAD_U32(p + 32) != 0;
  float g0 = LoadBeF32(base, mat_addr);
  float g1 = LoadBeF32(base, mat_addr + 4);
  const float dg0 = dmat_addr ? LoadBeF32(base, dmat_addr) : 0.0f;
  const float dg1 = dmat_addr ? LoadBeF32(base, dmat_addr + 4) : 0.0f;

  uint32_t fr = 0;
#if defined(__aarch64__)
  const uint64_t src_end = uint64_t(src) + uint64_t(frames) * 4;
  const uint64_t dst_end = uint64_t(dst) + uint64_t(frames) * 8;
  if (src_end <= (1ull << 32) && dst_end <= (1ull << 32) && frames >= 4 &&
      (dst_end <= src || src_end <= dst)) {
    const float gL_init[4] = {g0, g0 + dg0, g0 + 2.0f * dg0, g0 + 3.0f * dg0};
    const float gR_init[4] = {g1, g1 + dg1, g1 + 2.0f * dg1, g1 + 3.0f * dg1};
    float32x4_t vgL = vld1q_f32(gL_init);
    float32x4_t vgR = vld1q_f32(gR_init);
    const float32x4_t vdgL = vdupq_n_f32(4.0f * dg0);
    const float32x4_t vdgR = vdupq_n_f32(4.0f * dg1);
    for (; fr + 4 <= frames; fr += 4, src += 16, dst += 32) {
      const float32x4_t x = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + src)));
      float32x4_t outL = vmulq_f32(x, vgL);
      float32x4_t outR = vmulq_f32(x, vgR);
      float32x4_t lo = vzip1q_f32(outL, outR);
      float32x4_t hi = vzip2q_f32(outL, outR);
      if (accum) {
        const float32x4_t d0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst)));
        const float32x4_t d1 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst + 16)));
        lo = vaddq_f32(lo, d0);
        hi = vaddq_f32(hi, d1);
      }
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(lo)));
      vst1q_u8(base + dst + 16, vrev32q_u8(vreinterpretq_u8_f32(hi)));
      vgL = vaddq_f32(vgL, vdgL);
      vgR = vaddq_f32(vgR, vdgR);
    }
    g0 = vgetq_lane_f32(vgL, 0);
    g1 = vgetq_lane_f32(vgR, 0);
  }
#endif
  for (; fr < frames; ++fr, src += 4, dst += 8) {
    const float x = LoadBeF32(base, src);
    float o0 = x * g0;
    float o1 = x * g1;
    if (accum) {
      o0 += LoadBeF32(base, dst);
      o1 += LoadBeF32(base, dst + 4);
    }
    StoreBeF32(base, dst, o0);
    StoreBeF32(base, dst + 4, o1);
    g0 += dg0;
    g1 += dg1;
  }
}

// Native ARM64 NEON XAudio2 float 1->6 (mono to 5.1) volume matrix mixer (sub_82F62468).
REX_EXTERN(__imp__sub_82F62468);
extern "C" REX_FUNC(sub_82F62468) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t frames = REX_LOAD_U32(p + 20);
  if (frames == 0) return;
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  if (!src || !dst || !mat_addr || frames > 65536u) {
    __imp__sub_82F62468(ctx, base);
    return;
  }
  const bool accum = REX_LOAD_U32(p + 32) != 0;

  float g[6], dg[6];
  for (uint32_t o = 0; o < 6; ++o) {
    g[o] = LoadBeF32(base, mat_addr + o * 4);
    dg[o] = dmat_addr ? LoadBeF32(base, dmat_addr + o * 4) : 0.0f;
  }

#if defined(__aarch64__)
  float32x4_t vg0 = vld1q_f32(g);
  float32x2_t vg1 = vld1_f32(g + 4);
  const float32x4_t vdg0 = vld1q_f32(dg);
  const float32x2_t vdg1 = vld1_f32(dg + 4);
  if (accum) {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 24) {
      const float x = LoadBeF32(base, src);
      const float32x4_t d0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst)));
      const float32x2_t d1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + dst + 16)));
      const float32x4_t out0 = vfmaq_n_f32(d0, vg0, x);
      const float32x2_t out1 = vfma_n_f32(d1, vg1, x);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
      vg0 = vaddq_f32(vg0, vdg0);
      vg1 = vadd_f32(vg1, vdg1);
    }
  } else {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 24) {
      const float x = LoadBeF32(base, src);
      const float32x4_t out0 = vmulq_n_f32(vg0, x);
      const float32x2_t out1 = vmul_n_f32(vg1, x);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
      vg0 = vaddq_f32(vg0, vdg0);
      vg1 = vadd_f32(vg1, vdg1);
    }
  }
#else
  for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 24) {
    const float x = LoadBeF32(base, src);
    for (uint32_t o = 0; o < 6; ++o) {
      float out = x * g[o];
      if (accum) out += LoadBeF32(base, dst + o * 4);
      StoreBeF32(base, dst + o * 4, out);
      g[o] += dg[o];
    }
  }
#endif
}

// Native ARM64 NEON XAudio2 float 2->6 (stereo to 5.1) volume matrix mixer (sub_82F62878).
REX_EXTERN(__imp__sub_82F62878);
extern "C" REX_FUNC(sub_82F62878) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t total_in = REX_LOAD_U32(p + 20);
  if (total_in == 0) return;
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  if ((total_in & 1u) || total_in > 131072u || !src || !dst || !mat_addr) {
    __imp__sub_82F62878(ctx, base);
    return;
  }
  const uint32_t frames = total_in >> 1;
  const bool accum = REX_LOAD_U32(p + 32) != 0;

  float gL[6], gR[6], dgL[6], dgR[6];
  for (uint32_t o = 0; o < 6; ++o) {
    gL[o] = LoadBeF32(base, mat_addr + o * 8);
    gR[o] = LoadBeF32(base, mat_addr + o * 8 + 4);
    if (dmat_addr) {
      dgL[o] = LoadBeF32(base, dmat_addr + o * 8);
      dgR[o] = LoadBeF32(base, dmat_addr + o * 8 + 4);
    } else {
      dgL[o] = 0.0f;
      dgR[o] = 0.0f;
    }
  }

#if defined(__aarch64__)
  float32x4_t vgL0 = vld1q_f32(gL), vgR0 = vld1q_f32(gR);
  float32x2_t vgL1 = vld1_f32(gL + 4), vgR1 = vld1_f32(gR + 4);
  const float32x4_t vdgL0 = vld1q_f32(dgL), vdgR0 = vld1q_f32(dgR);
  const float32x2_t vdgL1 = vld1_f32(dgL + 4), vdgR1 = vld1_f32(dgR + 4);
  if (accum) {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 8, dst += 24) {
      const float32x2_t x = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + src)));
      const float s0 = vget_lane_f32(x, 0);
      const float s1 = vget_lane_f32(x, 1);
      const float32x4_t d0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst)));
      const float32x2_t d1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + dst + 16)));
      const float32x4_t out0 = vfmaq_n_f32(vfmaq_n_f32(d0, vgL0, s0), vgR0, s1);
      const float32x2_t out1 = vfma_n_f32(vfma_n_f32(d1, vgL1, s0), vgR1, s1);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
      vgL0 = vaddq_f32(vgL0, vdgL0);
      vgR0 = vaddq_f32(vgR0, vdgR0);
      vgL1 = vadd_f32(vgL1, vdgL1);
      vgR1 = vadd_f32(vgR1, vdgR1);
    }
  } else {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 8, dst += 24) {
      const float32x2_t x = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + src)));
      const float s0 = vget_lane_f32(x, 0);
      const float s1 = vget_lane_f32(x, 1);
      const float32x4_t out0 = vfmaq_n_f32(vmulq_n_f32(vgL0, s0), vgR0, s1);
      const float32x2_t out1 = vfma_n_f32(vmul_n_f32(vgL1, s0), vgR1, s1);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
      vgL0 = vaddq_f32(vgL0, vdgL0);
      vgR0 = vaddq_f32(vgR0, vdgR0);
      vgL1 = vadd_f32(vgL1, vdgL1);
      vgR1 = vadd_f32(vgR1, vdgR1);
    }
  }
#else
  for (uint32_t fr = 0; fr < frames; ++fr, src += 8, dst += 24) {
    const float s0 = LoadBeF32(base, src);
    const float s1 = LoadBeF32(base, src + 4);
    for (uint32_t o = 0; o < 6; ++o) {
      float out = std::fmaf(s1, gR[o], s0 * gL[o]);
      if (accum) out += LoadBeF32(base, dst + o * 4);
      StoreBeF32(base, dst + o * 4, out);
      gL[o] += dgL[o];
      gR[o] += dgR[o];
    }
  }
#endif
}

// Native ARM64 NEON XAudio2 int16 -> float 1->6 (mono PCM16 to 5.1) volume matrix mixer (sub_82F64B30).
REX_EXTERN(__imp__sub_82F64B30);
extern "C" REX_FUNC(sub_82F64B30) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t frames = REX_LOAD_U32(p + 20);
  if (frames == 0) return;
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  if (!src || !dst || !mat_addr || frames > 65536u) {
    __imp__sub_82F64B30(ctx, base);
    return;
  }
  const bool accum = REX_LOAD_U32(p + 32) != 0;

  float g[6], dg[6];
  for (uint32_t o = 0; o < 6; ++o) {
    g[o] = LoadBeF32(base, mat_addr + o * 4);
    dg[o] = dmat_addr ? LoadBeF32(base, dmat_addr + o * 4) : 0.0f;
  }

#if defined(__aarch64__)
  float32x4_t vg0 = vld1q_f32(g);
  float32x2_t vg1 = vld1_f32(g + 4);
  const float32x4_t vdg0 = vld1q_f32(dg);
  const float32x2_t vdg1 = vld1_f32(dg + 4);
  const float32x4_t vscale = vdupq_n_f32(1.0f / 32768.0f);
  uint32_t fr = 0;
  auto emit_one = [&](float x) {
    if (accum) {
      const float32x4_t d0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst)));
      const float32x2_t d1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + dst + 16)));
      const float32x4_t out0 = vfmaq_n_f32(d0, vg0, x);
      const float32x2_t out1 = vfma_n_f32(d1, vg1, x);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
    } else {
      const float32x4_t out0 = vmulq_n_f32(vg0, x);
      const float32x2_t out1 = vmul_n_f32(vg1, x);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out0)));
      vst1_u8(base + dst + 16, vrev32_u8(vreinterpret_u8_f32(out1)));
    }
    vg0 = vaddq_f32(vg0, vdg0);
    vg1 = vadd_f32(vg1, vdg1);
    dst += 24;
  };
  for (; fr + 4 <= frames; fr += 4, src += 8) {
    const int16x4_t raw = vreinterpret_s16_u8(vrev16_u8(vld1_u8(base + src)));
    const float32x4_t s = vmulq_f32(vcvtq_f32_s32(vmovl_s16(raw)), vscale);
    emit_one(vgetq_lane_f32(s, 0));
    emit_one(vgetq_lane_f32(s, 1));
    emit_one(vgetq_lane_f32(s, 2));
    emit_one(vgetq_lane_f32(s, 3));
  }
  for (; fr < frames; ++fr, src += 2) {
    emit_one(LoadBeI16ToF32(base, src));
  }
#else
  for (uint32_t fr = 0; fr < frames; ++fr, src += 2, dst += 24) {
    const float x = LoadBeI16ToF32(base, src);
    for (uint32_t o = 0; o < 6; ++o) {
      float out = x * g[o];
      if (accum) out += LoadBeF32(base, dst + o * 4);
      StoreBeF32(base, dst + o * 4, out);
      g[o] += dg[o];
    }
  }
#endif
}

// Native ARM64 NEON XAudio2 int16 -> float diagonal volume matrix mixer (sub_82F64F78).
REX_EXTERN(__imp__sub_82F64F78);
extern "C" REX_FUNC(sub_82F64F78) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t total = REX_LOAD_U32(p + 20);
  if (total == 0) return;
  const uint32_t in_ch = REX_LOAD_U32(p + 24);
  const bool same_gain = REX_LOAD_U32(p + 36) != 0;
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  if ((!same_gain && in_ch != 1 && in_ch != 2 && in_ch != 4) ||
      total > 262144u || !src || !dst || !mat_addr) {
    __imp__sub_82F64F78(ctx, base);
    return;
  }
  const bool accum = REX_LOAD_U32(p + 32) != 0;

  float g[4], dg[4];
  if (same_gain || in_ch == 1) {
    const float g0 = LoadBeF32(base, mat_addr);
    const float d0 = dmat_addr ? LoadBeF32(base, dmat_addr) : 0.0f;
    g[0] = g0;
    g[1] = g0 + d0;
    g[2] = g0 + 2.0f * d0;
    g[3] = g0 + 3.0f * d0;
    dg[0] = dg[1] = dg[2] = dg[3] = 4.0f * d0;
  } else if (in_ch == 2) {
    const float g0 = LoadBeF32(base, mat_addr);
    const float g1 = LoadBeF32(base, mat_addr + 12);
    const float d0 = dmat_addr ? LoadBeF32(base, dmat_addr) : 0.0f;
    const float d1 = dmat_addr ? LoadBeF32(base, dmat_addr + 12) : 0.0f;
    g[0] = g0;
    g[1] = g1;
    g[2] = g0 + d0;
    g[3] = g1 + d1;
    dg[0] = dg[2] = 2.0f * d0;
    dg[1] = dg[3] = 2.0f * d1;
  } else {
    g[0] = LoadBeF32(base, mat_addr);
    g[1] = LoadBeF32(base, mat_addr + 20);
    g[2] = LoadBeF32(base, mat_addr + 40);
    g[3] = LoadBeF32(base, mat_addr + 60);
    if (dmat_addr) {
      dg[0] = LoadBeF32(base, dmat_addr);
      dg[1] = LoadBeF32(base, dmat_addr + 20);
      dg[2] = LoadBeF32(base, dmat_addr + 40);
      dg[3] = LoadBeF32(base, dmat_addr + 60);
    } else {
      dg[0] = dg[1] = dg[2] = dg[3] = 0.0f;
    }
  }

  uint32_t i = 0;
#if defined(__aarch64__)
  float32x4_t vg = vld1q_f32(g);
  const float32x4_t vdg = vld1q_f32(dg);
  const float32x4_t vscale = vdupq_n_f32(1.0f / 32768.0f);
  if (accum) {
    for (; i + 4 <= total; i += 4, src += 8, dst += 16) {
      const int16x4_t raw = vreinterpret_s16_u8(vrev16_u8(vld1_u8(base + src)));
      const float32x4_t s = vmulq_f32(vcvtq_f32_s32(vmovl_s16(raw)), vscale);
      const float32x4_t d = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + dst)));
      const float32x4_t out = vfmaq_f32(d, s, vg);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out)));
      vg = vaddq_f32(vg, vdg);
    }
  } else {
    for (; i + 4 <= total; i += 4, src += 8, dst += 16) {
      const int16x4_t raw = vreinterpret_s16_u8(vrev16_u8(vld1_u8(base + src)));
      const float32x4_t s = vmulq_f32(vcvtq_f32_s32(vmovl_s16(raw)), vscale);
      const float32x4_t out = vmulq_f32(s, vg);
      vst1q_u8(base + dst, vrev32q_u8(vreinterpretq_u8_f32(out)));
      vg = vaddq_f32(vg, vdg);
    }
  }
  vst1q_f32(g, vg);
#else
  for (; i + 4 <= total; i += 4, src += 8, dst += 16) {
    for (uint32_t lane = 0; lane < 4; ++lane) {
      float out = LoadBeI16ToF32(base, src + lane * 2) * g[lane];
      if (accum) out += LoadBeF32(base, dst + lane * 4);
      StoreBeF32(base, dst + lane * 4, out);
      g[lane] += dg[lane];
    }
  }
#endif
  for (uint32_t lane = 0; i < total; ++i, ++lane, src += 2, dst += 4) {
    float out = LoadBeI16ToF32(base, src) * g[lane];
    if (accum) out += LoadBeF32(base, dst);
    StoreBeF32(base, dst, out);
  }
}

// Native ARM64 NEON XAudio2 combined 1-pole LP filter + 1->2 (mono to stereo) volume mixer (sub_82F74490).
REX_EXTERN(__imp__sub_82F74490);
extern "C" REX_FUNC(sub_82F74490) {
  const uint32_t p = ctx.r3.u32;
  const uint32_t flt = ctx.r4.u32;
  const uint32_t frames = REX_LOAD_U32(p + 20);
  if (frames == 0) return;
  uint32_t src = REX_LOAD_U32(p + 0);
  uint32_t dst = REX_LOAD_U32(p + 4);
  const uint32_t mat_addr = REX_LOAD_U32(p + 8);
  const uint32_t dmat_addr = REX_LOAD_U32(p + 12);
  if (!src || !dst || !mat_addr || !flt || frames > 65536u) {
    __imp__sub_82F74490(ctx, base);
    return;
  }
  const uint32_t lp_addr = REX_LOAD_U32(flt + 8);
  if (!lp_addr) {
    __imp__sub_82F74490(ctx, base);
    return;
  }
  const bool accum = REX_LOAD_U32(p + 32) != 0;
  const float f = LoadBeF32(base, flt + 28);
  const float one_minus_f = 1.0f - f;
  float lp = LoadBeF32(base, lp_addr);

  float g[2] = {LoadBeF32(base, mat_addr), LoadBeF32(base, mat_addr + 4)};
  const float dg[2] = {dmat_addr ? LoadBeF32(base, dmat_addr) : 0.0f,
                       dmat_addr ? LoadBeF32(base, dmat_addr + 4) : 0.0f};

#if defined(__aarch64__)
  float32x2_t vg = vld1_f32(g);
  const float32x2_t vdg = vld1_f32(dg);
  if (accum) {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 8) {
      lp = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp);
      const float32x2_t d = vreinterpret_f32_u8(vrev32_u8(vld1_u8(base + dst)));
      const float32x2_t out = vfma_n_f32(d, vg, lp);
      vst1_u8(base + dst, vrev32_u8(vreinterpret_u8_f32(out)));
      vg = vadd_f32(vg, vdg);
    }
  } else {
    for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 8) {
      lp = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp);
      const float32x2_t out = vmul_n_f32(vg, lp);
      vst1_u8(base + dst, vrev32_u8(vreinterpret_u8_f32(out)));
      vg = vadd_f32(vg, vdg);
    }
  }
#else
  for (uint32_t fr = 0; fr < frames; ++fr, src += 4, dst += 8) {
    lp = std::fmaf(LoadBeF32(base, src), f, one_minus_f * lp);
    for (uint32_t o = 0; o < 2; ++o) {
      float out = lp * g[o];
      if (accum) out += LoadBeF32(base, dst + o * 4);
      StoreBeF32(base, dst + o * 4, out);
      g[o] += dg[o];
    }
  }
#endif
  StoreBeF32(base, lp_addr, lp);
}
