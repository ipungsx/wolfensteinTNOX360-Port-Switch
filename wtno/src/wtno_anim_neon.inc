// Native ARM64 NEON skeletal animation keyframe lookup, translation lerp, and
// compressed quaternion unpack + nlerp + normalize hooks (v0.6.5).
// Targets the #1 multi-enemy combat CPU cluster across all 4 worker threads:
//   sub_82760E78 (~450 hits)  - 4x 64-bit CLZ
//   sub_82760F98              - 4x 64-bit 63 - CTZ
//   sub_82761180 (1,100 hits) - keyframe bitmask decoder
//   sub_82761AB0 (1,095 hits) - bone translation lerp (4 bones/iter)
//   sub_82761570 (1,844 hits) - bone compressed quaternion unpack + nlerp (4 bones/iter)

namespace {

static inline uint64_t WtnoLoadBeU64(const uint8_t* base, uint32_t addr) {
  uint64_t raw;
  std::memcpy(&raw, base + addr, sizeof(raw));
  return __builtin_bswap64(raw);
}

static inline uint32_t WtnoClz64(uint64_t x) {
  return x ? static_cast<uint32_t>(__builtin_clzll(x)) : 64u;
}

static inline uint32_t WtnoLastBit64(uint64_t x) {
  return x ? (63u - static_cast<uint32_t>(__builtin_ctzll(x))) : 0u;
}

// Host-side keyframe bitmask decoder shared by sub_82761180, sub_82761AB0, and
// sub_82761570. Produces native-endian host arrays (zero guest stack traffic).
static uint32_t WtnoDecodeAnimKeyframes(
    const uint8_t* __restrict base,
    uint32_t count,
    uint32_t frame,
    uint32_t num_frames,
    uint32_t stride,
    uint32_t key_base,
    uint32_t stream_ptr,
    uint32_t last_frame_ptr,
    uint32_t bitmask_ptr,
    uint8_t* __restrict out_f0,
    uint8_t* __restrict out_f1,
    uint16_t* __restrict out_o0,
    uint16_t* __restrict out_o1) {
  const uint32_t rounded = (count + 3u) & ~3u;
  if (rounded == 0u) {
    return 0u;
  }

  const uint32_t s_gt = (frame + 1u) & 0x7Fu;
  const uint64_t mask_gt = (s_gt >= 64u) ? 0ULL : (~0ULL >> s_gt);
  const uint64_t mask_le = ~mask_gt;

  const uint32_t s_nf = num_frames & 0x7Fu;
  const uint64_t mask_ge_nf = (s_nf >= 64u) ? 0ULL : (~0ULL >> s_nf);
  const uint64_t mask_valid = ~mask_ge_nf;

  const uint32_t bit_stride = (num_frames + 7u) >> 3;
  uint32_t cursor = stream_ptr - key_base;
  uint32_t first_off = 0u;
  uint32_t last_off = last_frame_ptr - key_base;
  uint32_t bm_addr = bitmask_ptr;

  for (uint32_t i = 0; i < rounded; ++i) {
    const uint64_t m = WtnoLoadBeU64(base, bm_addr);
    bm_addr += bit_stride;

    const uint64_t m_le = m & mask_le;
    const uint64_t m_gt_sent = (m & mask_gt) | mask_ge_nf;
    const uint64_t m_valid = m & mask_valid;

    out_f0[i] = static_cast<uint8_t>(WtnoLastBit64(m_le));
    out_f1[i] = static_cast<uint8_t>(WtnoClz64(m_gt_sent));

    const uint32_t c0_bytes = static_cast<uint32_t>(__builtin_popcountll(m_le)) * stride;
    const uint32_t ctot_bytes = static_cast<uint32_t>(__builtin_popcountll(m_valid)) * stride;

    const uint32_t after_k0 = cursor + c0_bytes;
    const uint32_t off0 = (c0_bytes == 0u) ? first_off : (after_k0 - stride);
    const uint32_t off1 = (ctot_bytes == c0_bytes) ? last_off : after_k0;

    out_o0[i] = static_cast<uint16_t>(off0);
    out_o1[i] = static_cast<uint16_t>(off1);

    cursor += ctot_bytes;
    first_off += stride;
    last_off += stride;
  }

  // Pad tail entries [count .. rounded-1] with entry [count-1], matching
  // sub_82761180 loc_82761524 so 4-wide SIMD never divides by zero.
  if ((count & 3u) != 0u) {
    const uint8_t pf0 = out_f0[count - 1u];
    const uint8_t pf1 = out_f1[count - 1u];
    const uint16_t po0 = out_o0[count - 1u];
    const uint16_t po1 = out_o1[count - 1u];
    for (uint32_t i = count; i < rounded; ++i) {
      out_f0[i] = pf0;
      out_f1[i] = pf1;
      out_o0[i] = po0;
      out_o1[i] = po1;
    }
  }

  return rounded;
}

#if defined(__aarch64__)
static inline float32x4_t WtnoLoadBeF32x4(const uint8_t* ptr) {
  return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(ptr)));
}

static inline void WtnoStoreBeF32x4(uint8_t* ptr, float32x4_t v) {
  vst1q_u8(ptr, vrev32q_u8(vreinterpretq_u8_f32(v)));
}

// Reconstruct 3 unpacked floats + 4th component sqrt(1 - sum3) for one 6-byte
// compressed quaternion. Returns float32x4_t {f0, f1, f2, f3} and outputs
// sum3 = f0^2 + f1^2 + f2^2 and 2-bit index byte.
static inline float32x4_t WtnoUnpackQuatVec3(
    const uint8_t* ptr,
    uint32_t v63_w0,
    uint32_t v63_w1,
    uint32_t mask_idx,
    uint32_t shift1,
    uint32_t shift2,
    float32x4_t vscale,
    float32x4_t vbias,
    float* out_sum3,
    uint8_t* out_code) {
  uint32_t w0, w1;
  std::memcpy(&w0, ptr + 0, 4);
  std::memcpy(&w1, ptr + 4, 4);
  w0 = __builtin_bswap32(w0);
  w1 = __builtin_bswap32(w1);

  const uint32_t idx_m = w0 & mask_idx;
  *out_code = static_cast<uint8_t>((idx_m >> shift1) | (idx_m >> shift2));

  const uint32_t m0 = w0 & v63_w0;
  const uint32_t m1 = w1 & v63_w1;
  const int16x4_t s16 = {
      static_cast<int16_t>(m0 >> 16),
      static_cast<int16_t>(m0 & 0xFFFFu),
      static_cast<int16_t>(m1 >> 16),
      static_cast<int16_t>(m1 & 0xFFFFu),
  };
  const float32x4_t f = vfmaq_f32(vbias, vcvtq_f32_s32(vmovl_s16(s16)), vscale);
  const float32x4_t sq = vmulq_f32(f, f);
  *out_sum3 = vgetq_lane_f32(sq, 0) + vgetq_lane_f32(sq, 1) + vgetq_lane_f32(sq, 2);
  return f;
}

static inline float32x4_t WtnoPermQuat(
    float32x4_t v3,
    float32x4_t w_vec,
    uint8x16_t perm_tbl,
    uint8x16_t v0_be,
    uint8_t code) {
  const uint8x16_t idx = vandq_u8(vaddq_u8(vdupq_n_u8(code), v0_be), vdupq_n_u8(0x0F));
  const uint8x16_t ctrl = vandq_u8(vqtbl1q_u8(perm_tbl, idx), vdupq_n_u8(0x1F));
  const uint8x16x2_t pair = {{vreinterpretq_u8_f32(v3), vreinterpretq_u8_f32(w_vec)}};
  return vreinterpretq_f32_u8(vqtbl2q_u8(pair, ctrl));
}
#endif

}  // namespace

// 8. sub_82760E78: 4x 64-bit CLZ on two 16-byte aligned BE bitmask vectors.
REX_EXTERN(__imp__sub_82760E78);
extern "C" REX_FUNC(sub_82760E78) {
  const uint32_t a = ctx.r3.u32 & ~0xFu;
  const uint32_t b = ctx.r4.u32 & ~0xFu;
  ctx.v1.u32[3] = WtnoClz64(WtnoLoadBeU64(base, a + 0u));
  ctx.v1.u32[2] = WtnoClz64(WtnoLoadBeU64(base, a + 8u));
  ctx.v1.u32[1] = WtnoClz64(WtnoLoadBeU64(base, b + 0u));
  ctx.v1.u32[0] = WtnoClz64(WtnoLoadBeU64(base, b + 8u));
}

// 9. sub_82760F98: 4x 64-bit (63 - CTZ) on two 16-byte aligned BE bitmask vectors.
REX_EXTERN(__imp__sub_82760F98);
extern "C" REX_FUNC(sub_82760F98) {
  const uint32_t a = ctx.r3.u32 & ~0xFu;
  const uint32_t b = ctx.r4.u32 & ~0xFu;
  ctx.v1.u32[3] = WtnoLastBit64(WtnoLoadBeU64(base, a + 0u));
  ctx.v1.u32[2] = WtnoLastBit64(WtnoLoadBeU64(base, a + 8u));
  ctx.v1.u32[1] = WtnoLastBit64(WtnoLoadBeU64(base, b + 0u));
  ctx.v1.u32[0] = WtnoLastBit64(WtnoLoadBeU64(base, b + 8u));
}

// 10. sub_82761180: Skeletal animation keyframe bitmask decoder (1,100 hits).
REX_EXTERN(__imp__sub_82761180);
extern "C" REX_FUNC(sub_82761180) {
  const uint32_t count = ctx.r3.u32;
  if (count > 256u) {
    __imp__sub_82761180(ctx, base);
    return;
  }
  const uint32_t out_buf = REX_LOAD_U32(ctx.r1.u32 + 84u);
  uint8_t f0[256], f1[256];
  uint16_t o0[256], o1[256];
  const uint32_t rounded = WtnoDecodeAnimKeyframes(
      base, count, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32,
      ctx.r7.u32, ctx.r8.u32, ctx.r9.u32, ctx.r10.u32,
      f0, f1, o0, o1);
  if (rounded != 0u) {
    std::memcpy(base + out_buf, f0, rounded);
    std::memcpy(base + out_buf + 256u, f1, rounded);
    for (uint32_t i = 0; i < rounded; ++i) {
      REX_STORE_U16(out_buf + 512u + i * 2u, o0[i]);
      REX_STORE_U16(out_buf + 1024u + i * 2u, o1[i]);
    }
  }
  ctx.r3.u64 = rounded;
}

// 11. sub_82761AB0: Skeletal animation bone translation lerp (1,095 hits).
REX_EXTERN(__imp__sub_82761AB0);
extern "C" REX_FUNC(sub_82761AB0) {
  const uint32_t count = ctx.r4.u32;
  if (count == 0u) {
    return;
  }
  if (count > 256u) {
    __imp__sub_82761AB0(ctx, base);
    return;
  }
  const uint32_t bone_idx_ptr = ctx.r3.u32;
  const uint32_t frame = ctx.r5.u32;
  const uint32_t num_frames = ctx.r6.u32;
  const uint32_t key_base = ctx.r8.u32;
  const uint32_t stream_ptr = ctx.r9.u32;
  const uint32_t last_frame_ptr = ctx.r10.u32;
  const uint32_t bitmask_ptr = REX_LOAD_U32(ctx.r1.u32 + 84u);
  const uint32_t out_base = REX_LOAD_U32(ctx.r1.u32 + 92u);
  const float cur_time = static_cast<float>(frame) + static_cast<float>(ctx.f1.f64);

  uint8_t f0[256], f1[256];
  uint16_t o0[256], o1[256];
  const uint32_t rounded = WtnoDecodeAnimKeyframes(
      base, count, frame, num_frames, 12u,
      key_base, stream_ptr, last_frame_ptr, bitmask_ptr,
      f0, f1, o0, o1);
  if (rounded == 0u) {
    return;
  }

  // Mask vector at 0x82090000 - 1520 = 0x8208FA10 (typically {~0, ~0, ~0, 0}).
  uint32_t mask_w[4];
  for (int k = 0; k < 4; ++k) {
    mask_w[k] = REX_LOAD_U32(0x8208FA10u + k * 4u);
  }

#if defined(__aarch64__)
  const uint32x4_t vmask = vld1q_u32(mask_w);
  for (uint32_t i = 0; i < rounded; ++i) {
    if (i + 4u < rounded) {
      __builtin_prefetch(base + key_base + o0[i + 4u], 0, 0);
      __builtin_prefetch(base + key_base + o1[i + 4u], 0, 0);
    }
    const float t0 = static_cast<float>(f0[i]);
    const float t1 = static_cast<float>(f1[i]);
    const float t = (cur_time - t0) / (t1 - t0);
    const float32x4_t k0 = vreinterpretq_f32_u32(
        vandq_u32(vreinterpretq_u32_f32(WtnoLoadBeF32x4(base + key_base + o0[i])), vmask));
    const float32x4_t k1 = vreinterpretq_f32_u32(
        vandq_u32(vreinterpretq_u32_f32(WtnoLoadBeF32x4(base + key_base + o1[i])), vmask));
    const float32x4_t res = vfmaq_n_f32(k0, vsubq_f32(k1, k0), t);
    const uint32_t dst_off = static_cast<uint32_t>(base[bone_idx_ptr + i]) << 4;
    WtnoStoreBeF32x4(base + ((out_base + dst_off) & ~0xFu), res);
  }
#else
  for (uint32_t i = 0; i < rounded; ++i) {
    const float t0 = static_cast<float>(f0[i]);
    const float t1 = static_cast<float>(f1[i]);
    const float t = (cur_time - t0) / (t1 - t0);
    const uint32_t a0 = key_base + o0[i];
    const uint32_t a1 = key_base + o1[i];
    const uint32_t dst = (out_base + (static_cast<uint32_t>(base[bone_idx_ptr + i]) << 4)) & ~0xFu;
    for (int k = 0; k < 4; ++k) {
      const uint32_t u0 = REX_LOAD_U32(a0 + k * 4u) & mask_w[k];
      const uint32_t u1 = REX_LOAD_U32(a1 + k * 4u) & mask_w[k];
      float v0f, v1f;
      std::memcpy(&v0f, &u0, 4);
      std::memcpy(&v1f, &u1, 4);
      const float r = v0f + t * (v1f - v0f);
      StoreBeF32(base, dst + k * 4u, r);
    }
  }
#endif
}

// 12. sub_82761570: Skeletal animation compressed quaternion unpack + nlerp +
//     normalize (#1 hotspot in entire game: 1,844 hits across 4 worker threads).
REX_EXTERN(__imp__sub_82761570);
extern "C" REX_FUNC(sub_82761570) {
  const uint32_t count = ctx.r4.u32;
  if (count == 0u) {
    return;
  }
  if (count > 256u) {
    __imp__sub_82761570(ctx, base);
    return;
  }
  const uint32_t bone_idx_ptr = ctx.r3.u32;
  const uint32_t frame = ctx.r5.u32;
  const uint32_t num_frames = ctx.r6.u32;
  const uint32_t key_base = ctx.r8.u32;
  const uint32_t stream_ptr = ctx.r9.u32;
  const uint32_t last_frame_ptr = ctx.r10.u32;
  const uint32_t bitmask_ptr = REX_LOAD_U32(ctx.r1.u32 + 84u);
  const uint32_t out_base = REX_LOAD_U32(ctx.r1.u32 + 92u);
  const float cur_time = static_cast<float>(frame) + static_cast<float>(ctx.f1.f64);

  uint8_t f0[256], f1[256];
  uint16_t o0[256], o1[256];
  const uint32_t rounded = WtnoDecodeAnimKeyframes(
      base, count, frame, num_frames, 6u,
      key_base, stream_ptr, last_frame_ptr, bitmask_ptr,
      f0, f1, o0, o1);
  if (rounded == 0u) {
    return;
  }

  // Exact .rdata constants at r8 = 0x8208FA70.
  constexpr uint32_t kCBase = 0x8208FA70u;
  const float scale = LoadBeF32(base, kCBase - 324u);
  const float bias = LoadBeF32(base, kCBase - 320u);
  const uint32_t mask_idx = REX_LOAD_U32(kCBase - 160u);
  const uint32_t shift1 = REX_LOAD_U32(kCBase + 0u) & 0x1Fu;
  const uint32_t shift2 = REX_LOAD_U32(kCBase - 16u) & 0x1Fu;
  const uint32_t v63_w0 = REX_LOAD_U32(kCBase - 128u);
  const uint32_t v63_w1 = REX_LOAD_U32(kCBase - 124u);

#if defined(__aarch64__)
  const float32x4_t vscale = vdupq_n_f32(scale);
  const float32x4_t vbias = vdupq_n_f32(bias);
  const float32x4_t vone = vdupq_n_f32(1.0f);
  const float32x4_t vzero = vdupq_n_f32(0.0f);
  const float32x4_t vcur = vdupq_n_f32(cur_time);

  const uint8x16_t v0_be = vld1q_u8(base + kCBase - 144u);
  const uint8x16_t perm_tbl[4] = {
      vld1q_u8(base + kCBase - 224u),  // v59 (lane 0 -> bytes 16..19)
      vld1q_u8(base + kCBase - 208u),  // v58 (lane 1 -> bytes 20..23)
      vld1q_u8(base + kCBase - 192u),  // v57 (lane 2 -> bytes 24..27)
      vld1q_u8(base + kCBase - 176u),  // v56 (lane 3 -> bytes 28..31)
  };

  for (uint32_t i = 0; i < rounded; i += 4u) {
    if (i + 4u < rounded) {
      __builtin_prefetch(base + key_base + o0[i + 4u], 0, 0);
      __builtin_prefetch(base + key_base + o1[i + 4u], 0, 0);
      __builtin_prefetch(base + key_base + o0[i + 6u], 0, 0);
      __builtin_prefetch(base + key_base + o1[i + 6u], 0, 0);
    }
    const float32x4_t vf0 = {
        static_cast<float>(f0[i + 0u]), static_cast<float>(f0[i + 1u]),
        static_cast<float>(f0[i + 2u]), static_cast<float>(f0[i + 3u]),
    };
    const float32x4_t vf1 = {
        static_cast<float>(f1[i + 0u]), static_cast<float>(f1[i + 1u]),
        static_cast<float>(f1[i + 2u]), static_cast<float>(f1[i + 3u]),
    };
    const float32x4_t vt = vdivq_f32(vsubq_f32(vcur, vf0), vsubq_f32(vf1, vf0));
    float t_arr[4];
    vst1q_f32(t_arr, vt);

    float32x4_t qa3[4], qb3[4];
    float sum3_a[4], sum3_b[4];
    uint8_t code_a[4], code_b[4];
    for (int j = 0; j < 4; ++j) {
      qa3[j] = WtnoUnpackQuatVec3(
          base + key_base + o0[i + j], v63_w0, v63_w1, mask_idx, shift1, shift2,
          vscale, vbias, &sum3_a[j], &code_a[j]);
      qb3[j] = WtnoUnpackQuatVec3(
          base + key_base + o1[i + j], v63_w0, v63_w1, mask_idx, shift1, shift2,
          vscale, vbias, &sum3_b[j], &code_b[j]);
    }

    const float32x4_t wa = vsqrtq_f32(vmaxq_f32(vzero, vsubq_f32(vone, vld1q_f32(sum3_a))));
    const float32x4_t wb = vsqrtq_f32(vmaxq_f32(vzero, vsubq_f32(vone, vld1q_f32(sum3_b))));

    float32x4_t qout[4];
    float len2[4];
    for (int j = 0; j < 4; ++j) {
      const float32x4_t qa = WtnoPermQuat(qa3[j], wa, perm_tbl[j], v0_be, code_a[j]);
      const float32x4_t qb = WtnoPermQuat(qb3[j], wb, perm_tbl[j], v0_be, code_b[j]);
      const float dot = vaddvq_f32(vmulq_f32(qa, qb));
      const float tj = t_arr[j];
      const float tb = (dot < 0.0f) ? -tj : tj;
      const float32x4_t q = vfmaq_n_f32(vmulq_n_f32(qa, 1.0f - tj), qb, tb);
      qout[j] = q;
      len2[j] = vaddvq_f32(vmulq_f32(q, q));
    }

    const float32x4_t vlen2 = vld1q_f32(len2);
    float32x4_t rsq = vrsqrteq_f32(vlen2);
    rsq = vmulq_f32(rsq, vrsqrtsq_f32(vmulq_f32(vlen2, rsq), rsq));
    float inv_len[4];
    vst1q_f32(inv_len, rsq);

    for (int j = 0; j < 4; ++j) {
      const uint32_t dst_off = static_cast<uint32_t>(base[bone_idx_ptr + i + j]) << 4;
      WtnoStoreBeF32x4(base + ((out_base + dst_off) & ~0xFu), vmulq_n_f32(qout[j], inv_len[j]));
    }
  }
#else
  // Portable x86_64/scalar path using identical .rdata permute tables for Linux testing.
  const uint8_t* v0_be = base + kCBase - 144u;
  const uint8_t* perm_tbl[4] = {
      base + kCBase - 224u,
      base + kCBase - 208u,
      base + kCBase - 192u,
      base + kCBase - 176u,
  };

  auto unpack_vec3 = [&](uint32_t addr, float out_f[4], uint8_t* out_code) -> float {
    const uint32_t w0 = REX_LOAD_U32(addr + 0u);
    const uint32_t w1 = REX_LOAD_U32(addr + 4u);
    const uint32_t idx_m = w0 & mask_idx;
    *out_code = static_cast<uint8_t>((idx_m >> shift1) | (idx_m >> shift2));
    const uint32_t m0 = w0 & v63_w0;
    const uint32_t m1 = w1 & v63_w1;
    out_f[0] = static_cast<float>(static_cast<int16_t>(m0 >> 16)) * scale + bias;
    out_f[1] = static_cast<float>(static_cast<int16_t>(m0 & 0xFFFFu)) * scale + bias;
    out_f[2] = static_cast<float>(static_cast<int16_t>(m1 >> 16)) * scale + bias;
    out_f[3] = static_cast<float>(static_cast<int16_t>(m1 & 0xFFFFu)) * scale + bias;
    return out_f[0] * out_f[0] + out_f[1] * out_f[1] + out_f[2] * out_f[2];
  };

  auto perm_quat = [&](const float v3[4], const float w_arr[4], int j, uint8_t code, float out_q[4]) {
    const uint8_t* tbl = perm_tbl[j];
    for (int lane = 0; lane < 4; ++lane) {
      const uint8_t idx = static_cast<uint8_t>((code + v0_be[lane * 4]) & 0x0Fu);
      const uint8_t src_word = (tbl[idx] & 0x1Fu) >> 2;
      out_q[lane] = (src_word < 4u) ? v3[src_word] : w_arr[src_word - 4u];
    }
  };

  for (uint32_t i = 0; i < rounded; i += 4u) {
    float qa3[4][4], qb3[4][4];
    float wa[4], wb[4];
    uint8_t code_a[4], code_b[4];
    for (int j = 0; j < 4; ++j) {
      const float sa = unpack_vec3(key_base + o0[i + j], qa3[j], &code_a[j]);
      const float sb = unpack_vec3(key_base + o1[i + j], qb3[j], &code_b[j]);
      wa[j] = std::sqrt(std::max(0.0f, 1.0f - sa));
      wb[j] = std::sqrt(std::max(0.0f, 1.0f - sb));
    }
    for (int j = 0; j < 4; ++j) {
      float qa[4], qb[4];
      perm_quat(qa3[j], wa, j, code_a[j], qa);
      perm_quat(qb3[j], wb, j, code_b[j], qb);
      const float t0 = static_cast<float>(f0[i + j]);
      const float t1 = static_cast<float>(f1[i + j]);
      const float t = (cur_time - t0) / (t1 - t0);
      const float dot = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
      const float tb = (dot < 0.0f) ? -t : t;
      const float om = 1.0f - t;
      float q[4];
      for (int k = 0; k < 4; ++k) {
        q[k] = om * qa[k] + tb * qb[k];
      }
      const float len2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
      const float inv = (len2 > 0.0f) ? (1.0f / std::sqrt(len2)) : 1.0f;
      const uint32_t dst = (out_base + (static_cast<uint32_t>(base[bone_idx_ptr + i + j]) << 4)) & ~0xFu;
      for (int k = 0; k < 4; ++k) {
        StoreBeF32(base, dst + k * 4u, q[k] * inv);
      }
    }
  }
#endif
}

// 13. sub_82762818: Skeletal additive joint pose blend (#1 unhooked hotspot in
//     v0.6.5: 395.3 hits across all 4 worker threads).
//     Processes ((count - 1) >> 3) + 1 blocks of 8 joints:
//       w = weightA[i] * weightB[i] * (global_weight * scale * scale)
//       Q_out = normalize((1 - w) * Qa +/- w * (Qa * Qb))
//       S_out = Sa - w * (Sa - Sa * (Sb & v63))
//       T_out = Ta + w * Tb
REX_EXTERN(__imp__sub_82762818);
extern "C" REX_FUNC(sub_82762818) {
  const uint32_t count = ctx.r3.u32;
  if (count == 0u) {
    return;
  }
  const uint32_t rounded8 = (((count - 1u) >> 3) + 1u) * 8u;
  const uint32_t wA_ptr = ctx.r5.u32;
  const uint32_t qa_ptr = ctx.r6.u32 & ~0xFu;
  const uint32_t sa_ptr = ctx.r7.u32 & ~0xFu;
  const uint32_t ta_ptr = ctx.r8.u32 & ~0xFu;
  const uint32_t flags_in = ctx.r9.u32;
  const uint32_t qb_ptr = ctx.r10.u32 & ~0xFu;

  const uint32_t sb_ptr = REX_LOAD_U32(ctx.r1.u32 + 84u) & ~0xFu;
  const uint32_t tb_ptr = REX_LOAD_U32(ctx.r1.u32 + 92u) & ~0xFu;
  const uint32_t wB_ptr = REX_LOAD_U32(ctx.r1.u32 + 100u);
  const uint32_t qout_ptr = REX_LOAD_U32(ctx.r1.u32 + 108u) & ~0xFu;
  const uint32_t sout_ptr = REX_LOAD_U32(ctx.r1.u32 + 116u) & ~0xFu;
  const uint32_t tout_ptr = REX_LOAD_U32(ctx.r1.u32 + 124u) & ~0xFu;
  const uint32_t flags_out = REX_LOAD_U32(ctx.r1.u32 + 132u);

  const float global_w = static_cast<float>(ctx.f1.f64);
  const float scale = LoadBeF32(base, 0x8208FB70u + 16u);
  const float w_mul = global_w * scale * scale;

  if (flags_out != flags_in) {
    std::memmove(base + (flags_out & ~3u), base + (flags_in & ~3u), rounded8);
  }

  uint32_t mask_w[4];
  for (int k = 0; k < 4; ++k) {
    mask_w[k] = REX_LOAD_U32(0x8208FA10u + k * 4u);
  }

#if defined(__aarch64__)
  const uint32x4_t vmask = vld1q_u32(mask_w);
  const float32x4_t vone = vdupq_n_f32(1.0f);
  const float32x4_t vwmul = vdupq_n_f32(w_mul);
  const uint32x4_t vsign = vdupq_n_u32(0x80000000u);

  for (uint32_t i = 0; i < rounded8; i += 4u) {
    const uint32_t off0 = i << 4;
    if (i + 8u < rounded8) {
      const uint32_t pfo = (i + 8u) << 4;
      __builtin_prefetch(base + qa_ptr + pfo, 0, 0);
      __builtin_prefetch(base + qb_ptr + pfo, 0, 0);
      __builtin_prefetch(base + sa_ptr + pfo, 0, 0);
      __builtin_prefetch(base + sb_ptr + pfo, 0, 0);
      __builtin_prefetch(base + ta_ptr + pfo, 0, 0);
      __builtin_prefetch(base + tb_ptr + pfo, 0, 0);
    }

    // Load 4 uint8 weights from wA and wB directly into float32x4_t.
    const uint32x4_t wa_u32 = {
        base[wA_ptr + i + 0u], base[wA_ptr + i + 1u],
        base[wA_ptr + i + 2u], base[wA_ptr + i + 3u],
    };
    const uint32x4_t wb_u32 = {
        base[wB_ptr + i + 0u], base[wB_ptr + i + 1u],
        base[wB_ptr + i + 2u], base[wB_ptr + i + 3u],
    };
    const float32x4_t vw = vmulq_f32(
        vmulq_f32(vcvtq_f32_u32(wa_u32), vcvtq_f32_u32(wb_u32)), vwmul);

    // Hardware deinterleaving load of 4 quaternions -> SOA (x, y, z, w).
    const uint32x4x4_t qa_raw = vld4q_u32(reinterpret_cast<const uint32_t*>(base + qa_ptr + off0));
    const uint32x4x4_t qb_raw = vld4q_u32(reinterpret_cast<const uint32_t*>(base + qb_ptr + off0));
    const float32x4_t ax = vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(qa_raw.val[0])));
    const float32x4_t ay = vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(qa_raw.val[1])));
    const float32x4_t az = vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(qa_raw.val[2])));
    const float32x4_t aw = vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(qa_raw.val[3])));
    const float32x4_t bx = vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(qb_raw.val[0])));
    const float32x4_t by = vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(qb_raw.val[1])));
    const float32x4_t bz = vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(qb_raw.val[2])));
    const float32x4_t bw = vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(qb_raw.val[3])));

    // 4-wide SOA quaternion multiply: p = qa * qb
    const float32x4_t px = vfmsq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(ax, bw), aw, bx), az, by), ay, bz);
    const float32x4_t py = vfmsq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(ay, bw), aw, by), ax, bz), az, bx);
    const float32x4_t pz = vfmsq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(az, bw), aw, bz), ay, bx), ax, by);
    const float32x4_t pw = vfmsq_f32(vfmsq_f32(vfmsq_f32(vmulq_f32(aw, bw), ax, bx), ay, by), az, bz);

    // 4-wide shortest-path nlerp + rsqrt normalize
    const float32x4_t dot = vfmaq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(ax, px), ay, py), az, pz), aw, pw);
    const float32x4_t vws = vreinterpretq_f32_u32(
        veorq_u32(vreinterpretq_u32_f32(vw), vandq_u32(vreinterpretq_u32_f32(dot), vsign)));
    const float32x4_t vom = vsubq_f32(vone, vw);

    const float32x4_t qx = vfmaq_f32(vmulq_f32(vom, ax), vws, px);
    const float32x4_t qy = vfmaq_f32(vmulq_f32(vom, ay), vws, py);
    const float32x4_t qz = vfmaq_f32(vmulq_f32(vom, az), vws, pz);
    const float32x4_t qw = vfmaq_f32(vmulq_f32(vom, aw), vws, pw);

    const float32x4_t len2 = vfmaq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(qx, qx), qy, qy), qz, qz), qw, qw);
    float32x4_t rsq = vrsqrteq_f32(len2);
    rsq = vmulq_f32(rsq, vrsqrtsq_f32(vmulq_f32(len2, rsq), rsq));

    const uint32x4x4_t qout_raw = {{
        vreinterpretq_u32_u8(vrev32q_u8(vreinterpretq_u8_f32(vmulq_f32(qx, rsq)))),
        vreinterpretq_u32_u8(vrev32q_u8(vreinterpretq_u8_f32(vmulq_f32(qy, rsq)))),
        vreinterpretq_u32_u8(vrev32q_u8(vreinterpretq_u8_f32(vmulq_f32(qz, rsq)))),
        vreinterpretq_u32_u8(vrev32q_u8(vreinterpretq_u8_f32(vmulq_f32(qw, rsq)))),
    }};
    vst4q_u32(reinterpret_cast<uint32_t*>(base + qout_ptr + off0), qout_raw);

    // Scale & translation (4 joints, using register lanes directly)
    for (int j = 0; j < 4; ++j) {
      const uint32_t off = off0 + (static_cast<uint32_t>(j) << 4);
      const float32x4_t sa = WtnoLoadBeF32x4(base + sa_ptr + off);
      const float32x4_t sb = vreinterpretq_f32_u32(
          vandq_u32(vreinterpretq_u32_f32(WtnoLoadBeF32x4(base + sb_ptr + off)), vmask));
      const float32x4_t sdiff = vfmsq_f32(sa, sa, sb);
      const float32x4_t ta = WtnoLoadBeF32x4(base + ta_ptr + off);
      const float32x4_t tb = WtnoLoadBeF32x4(base + tb_ptr + off);
      float32x4_t sout, tout;
      if (j == 0) {
        sout = vfmsq_laneq_f32(sa, sdiff, vw, 0);
        tout = vfmaq_laneq_f32(ta, tb, vw, 0);
      } else if (j == 1) {
        sout = vfmsq_laneq_f32(sa, sdiff, vw, 1);
        tout = vfmaq_laneq_f32(ta, tb, vw, 1);
      } else if (j == 2) {
        sout = vfmsq_laneq_f32(sa, sdiff, vw, 2);
        tout = vfmaq_laneq_f32(ta, tb, vw, 2);
      } else {
        sout = vfmsq_laneq_f32(sa, sdiff, vw, 3);
        tout = vfmaq_laneq_f32(ta, tb, vw, 3);
      }
      WtnoStoreBeF32x4(base + sout_ptr + off, sout);
      WtnoStoreBeF32x4(base + tout_ptr + off, tout);
    }
  }
#else
  for (uint32_t i = 0; i < rounded8; ++i) {
    const float wj = static_cast<float>(base[wA_ptr + i]) *
                     static_cast<float>(base[wB_ptr + i]) * w_mul;
    const uint32_t off = i << 4;
    float qa[4], qb[4];
    for (int k = 0; k < 4; ++k) {
      qa[k] = LoadBeF32(base, qa_ptr + off + k * 4u);
      qb[k] = LoadBeF32(base, qb_ptr + off + k * 4u);
    }
    const float p[4] = {
        qa[0] * qb[3] + qa[3] * qb[0] + qa[2] * qb[1] - qa[1] * qb[2],
        qa[1] * qb[3] + qa[3] * qb[1] + qa[0] * qb[2] - qa[2] * qb[0],
        qa[2] * qb[3] + qa[3] * qb[2] + qa[1] * qb[0] - qa[0] * qb[1],
        qa[3] * qb[3] - qa[0] * qb[0] - qa[1] * qb[1] - qa[2] * qb[2],
    };
    const float dot = qa[0] * p[0] + qa[1] * p[1] + qa[2] * p[2] + qa[3] * p[3];
    const float ws = (dot < 0.0f) ? -wj : wj;
    const float om = 1.0f - wj;
    float q[4];
    for (int k = 0; k < 4; ++k) q[k] = om * qa[k] + ws * p[k];
    const float len2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    const float inv = (len2 > 0.0f) ? (1.0f / std::sqrt(len2)) : 1.0f;
    for (int k = 0; k < 4; ++k) StoreBeF32(base, qout_ptr + off + k * 4u, q[k] * inv);

    for (int k = 0; k < 4; ++k) {
      const float sa = LoadBeF32(base, sa_ptr + off + k * 4u);
      const uint32_t sbu = REX_LOAD_U32(sb_ptr + off + k * 4u) & mask_w[k];
      float sb;
      std::memcpy(&sb, &sbu, 4);
      const float sout = sa - wj * (sa - sa * sb);
      StoreBeF32(base, sout_ptr + off + k * 4u, sout);

      const float ta = LoadBeF32(base, ta_ptr + off + k * 4u);
      const float tb = LoadBeF32(base, tb_ptr + off + k * 4u);
      StoreBeF32(base, tout_ptr + off + k * 4u, ta + wj * tb);
    }
  }
#endif
}

