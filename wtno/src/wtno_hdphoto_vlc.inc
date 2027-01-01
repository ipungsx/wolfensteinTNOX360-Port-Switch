// Auto-generated bit-exact register-resident implementation of sub_82832668
// (#1 multi-enemy combat hotspot: 582.4 hits across all 4 worker threads).
// Keeps bitbuf/bitcnt/bs_cur/bs_end/bs_cnt and r3..r10 in CPU registers,
// inlining all 31 sub_8282E250 refill calls with single-load bswap64.
REX_EXTERN(__imp__sub_82832668);
extern "C" REX_FUNC(sub_82832668) {
  PPCXERRegister xer{};
  PPCCRRegister cr6{};
  PPCRegister r3 = ctx.r3, r4 = ctx.r4, r5 = ctx.r5, r6 = ctx.r6;
  PPCRegister r7 = ctx.r7, r8 = ctx.r8, r9 = ctx.r9, r10 = ctx.r10;
  PPCRegister r11{}, r14{}, r15{}, r16{}, r17{}, r18{}, r19{}, r20{};
  PPCRegister r21{}, r22{}, r23{}, r24{}, r25{}, r26{}, r27{}, r28{};
  PPCRegister r29{}, r30{}, r31{};
  uint32_t s80 = 0, s292 = 0, s308 = 0;
  uint64_t s88 = 0, s96 = 0;
  const uint32_t bs_addr = r6.u32;
  const uint32_t bs_end = REX_LOAD_U32(bs_addr + 20u);
  uint32_t bs_cur = REX_LOAD_U32(bs_addr + 24u);
  uint32_t bs_cnt = REX_LOAD_U32(bs_addr + 28u);
  auto refill = [&]() {
    const int32_t rem = static_cast<int32_t>(bs_end - bs_cur);
    if (__builtin_expect(rem >= 8, 1)) {
      uint64_t raw;
      std::memcpy(&raw, base + bs_cur, sizeof(raw));
      s96 = (s96 << 48) | (__builtin_bswap64(raw) >> 16);
      s88 += 48u;
      bs_cur += 6u;
      bs_cnt += 6u;
    } else {
      // Exact boundary semantics of sub_8282E250 when rem < 8
      uint64_t bb = s96;
      for (int k = 0; k < 6; ++k) {
        const int32_t idx = (rem - (k + 1) < 0) ? (-1 ^ k) : k;
        bb = (bb << 8) | base[bs_cur + static_cast<uint32_t>(idx)];
      }
      s96 = bb;
      s88 += 48u;
      bs_cur += (rem >= 0) ? 6u : 0u;
      bs_cnt += 6u;
    }
  };
  auto flush_bs = [&]() {
    REX_STORE_U32(bs_addr + 24u, bs_cur);
    REX_STORE_U32(bs_addr + 28u, bs_cnt);
  };
  r11.u64 = __builtin_rotateleft64(r8.u32 | (r8.u64 << 32), 1) & 0x1FE;
  s292 = r5.u32;
  r10.u64 = r8.u32 & 0xFF;
  s308 = r7.u32;
  r23.u64 = r6.u64;
  r6.u64 = REX_LOAD_U64(r6.u32 + 0);
  r10.u64 = r10.u64 + r11.u64;
  r25.s64 = 1;
  s80 = r10.u32;
  r10.u64 = __builtin_rotateleft64(r10.u32 | (r10.u64 << 32), 6) & 0xFFFFFFC0;
  r14.u64 = r3.u64;
  r11.u64 = REX_LOAD_U64(r23.u32 + 8);
  r30.u64 = r10.u64 + r4.u64;
  r16.u64 = r4.u64;
  s96 = r6.u64;
  r19.u64 = r5.u64;
  r20.u64 = r7.u64;
  r15.u64 = r7.u8 & 0x20 ? 0 : (r25.u32 << (r7.u8 & 0x3F));
  r29.u64 = REX_LOAD_U32(r30.u32 + 4);
  cr6.compare<uint64_t>(r11.u64, 5, xer);
  s88 = r11.u64;
  if (!cr6.lt) goto loc_828326E4;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_828326E4:
  r10.s64 = r11.s64 + -5;
  r9.s64 = 0;
  r8.u64 = r10.u8 & 0x40 ? 0 : (r6.u64 >> (r10.u8 & 0x7F));
  r7.u64 = __builtin_rotateleft64(r8.u32 | (r8.u64 << 32), 1) & 0x3E;
  r17.u64 = r9.u64 | 32768;
  r5.u64 = REX_LOAD_U16(r7.u32 + r29.u32);
  r31.s64 = r5.s16;
  cr6.compare<int32_t>(r31.s32, 0, xer);
  if (cr6.lt) goto loc_82832718;
  r10.u64 = r31.u64 & 0x7;
  xer.ca = (r31.s32 < 0) & ((r31.u32 & 0x7) != 0);
  r31.s64 = r31.s32 >> 3;
  r11.u64 = r11.u64 - r10.u64;
  goto loc_82832784;
loc_82832718:
  r8.u64 = r10.u64;
  s88 = r10.u64;
  cr6.compare<uint64_t>(r10.u64, 16, xer);
  if (!cr6.lt) goto loc_82832740;
  refill();
  r6.u64 = s96;
  r8.u64 = s88;
loc_82832740:
  r11.s64 = r8.s64 + -16;
  r10.s64 = 0;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r11.u64 = r9.u32 & 0xFFFF;
loc_82832750:
  r11.u64 = __builtin_rotateleft64(r11.u32 | (r11.u64 << 32), 1) & 0xFFFFFFFE;
  r10.s64 = r10.s64 + 1;
  xer.ca = (r11.s32 < 0) & ((r11.u32 & 0xFFFF) != 0);
  r9.s64 = r11.s32 >> 16;
  r9.u64 = r9.u32 & 0x1;
  r7.u64 = r9.u64 + r31.u64;
  r5.u64 = r7.u64 + r17.u64;
  r4.u64 = __builtin_rotateleft64(r5.u32 | (r5.u64 << 32), 1) & 0xFFFFFFFE;
  r3.u64 = REX_LOAD_U16(r4.u32 + r29.u32);
  r31.s64 = r3.s16;
  cr6.compare<int32_t>(r31.s32, 0, xer);
  if (cr6.lt) goto loc_82832750;
  r11.u64 = r10.u64 & 0xFFFFFFFF;
  r11.u64 = r8.u64 - r11.u64;
loc_82832784:
  r9.u64 = REX_LOAD_U32(r30.u32 + 8);
  r7.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r5.u64 = REX_LOAD_U32(r30.u32 + 12);
  cr6.compare<uint64_t>(r11.u64, 1, xer);
  r10.u64 = REX_LOAD_U32(r30.u32 + 28);
  r8.u64 = REX_LOAD_U32(r30.u32 + 32);
  s88 = r11.u64;
  r9.u64 = REX_LOAD_U32(r9.u32 + r7.u32);
  r7.u64 = REX_LOAD_U32(r5.u32 + r7.u32);
  r4.u64 = r9.u64 + r10.u64;
  r3.u64 = r7.u64 + r8.u64;
  REX_STORE_U32(r30.u32 + 28, r4.u32);
  REX_STORE_U32(r30.u32 + 32, r3.u32);
  if (!cr6.lt) goto loc_828327D4;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_828327D4:
  r11.s64 = r11.s64 + -1;
  r27.u64 = r31.u32 & 0x1;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r8.u64 = r10.u32 & 0x1;
  xer.ca = (r31.s32 < 0) & ((r31.u32 & 0x3) != 0);
  r24.s64 = r31.s32 >> 2;
  r7.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 0) & 0x2;
  r10.s64 = -2113339392;
  r9.s64 = -2113339392;
  r26.s64 = static_cast<int64_t>(-r8.u64);
  r18.u64 = r24.u64 & r27.u64;
  r8.u64 = r15.u64;
  cr6.compare<int32_t>(r7.s32, 0, xer);
  r22.s64 = r10.s64 + -28436;
  r21.s64 = r9.s64 + -27264;
  if (cr6.eq) goto loc_82832AA8;
  r10.s64 = r18.s64 + 6;
  cr6.compare<uint64_t>(r11.u64, 5, xer);
  r10.u64 = __builtin_rotateleft64(r10.u32 | (r10.u64 << 32), 6) & 0xFFFFFFC0;
  r29.u64 = r10.u64 + r16.u64;
  r30.u64 = REX_LOAD_U32(r29.u32 + 4);
  if (!cr6.lt) goto loc_82832844;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832844:
  r10.s64 = r11.s64 + -5;
  r9.u64 = r10.u8 & 0x40 ? 0 : (r6.u64 >> (r10.u8 & 0x7F));
  r8.u64 = __builtin_rotateleft64(r9.u32 | (r9.u64 << 32), 1) & 0x3E;
  r7.u64 = REX_LOAD_U16(r8.u32 + r30.u32);
  r31.s64 = r7.s16;
  cr6.compare<int32_t>(r31.s32, 0, xer);
  if (cr6.lt) goto loc_82832870;
  r10.u64 = r31.u64 & 0x7;
  xer.ca = (r31.s32 < 0) & ((r31.u32 & 0x7) != 0);
  r31.s64 = r31.s32 >> 3;
  r11.u64 = r11.u64 - r10.u64;
  goto loc_828328DC;
loc_82832870:
  r8.u64 = r10.u64;
  s88 = r10.u64;
  cr6.compare<uint64_t>(r10.u64, 16, xer);
  if (!cr6.lt) goto loc_82832898;
  refill();
  r6.u64 = s96;
  r8.u64 = s88;
loc_82832898:
  r11.s64 = r8.s64 + -16;
  r10.s64 = 0;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r11.u64 = r9.u32 & 0xFFFF;
loc_828328A8:
  r11.u64 = __builtin_rotateleft64(r11.u32 | (r11.u64 << 32), 1) & 0xFFFFFFFE;
  r10.s64 = r10.s64 + 1;
  xer.ca = (r11.s32 < 0) & ((r11.u32 & 0xFFFF) != 0);
  r9.s64 = r11.s32 >> 16;
  r9.u64 = r9.u32 & 0x1;
  r7.u64 = r9.u64 + r31.u64;
  r5.u64 = r7.u64 + r17.u64;
  r4.u64 = __builtin_rotateleft64(r5.u32 | (r5.u64 << 32), 1) & 0xFFFFFFFE;
  r3.u64 = REX_LOAD_U16(r4.u32 + r30.u32);
  r31.s64 = r3.s16;
  cr6.compare<int32_t>(r31.s32, 0, xer);
  if (cr6.lt) goto loc_828328A8;
  r11.u64 = r10.u64 & 0xFFFFFFFF;
  r11.u64 = r8.u64 - r11.u64;
loc_828328DC:
  r9.u64 = REX_LOAD_U32(r29.u32 + 8);
  r30.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r10.u64 = REX_LOAD_U32(r29.u32 + 28);
  cr6.compare<int32_t>(r31.s32, 2, xer);
  s88 = r11.u64;
  r9.u64 = REX_LOAD_U32(r9.u32 + r30.u32);
  r8.u64 = r9.u64 + r10.u64;
  REX_STORE_U32(r29.u32 + 28, r8.u32);
  if (!cr6.lt) goto loc_82832908;
  r10.s64 = r31.s64 + 2;
  goto loc_82832AA4;
loc_82832908:
  cr6.compare<int32_t>(r31.s32, 6, xer);
  if (!cr6.lt) goto loc_82832964;
  r10.s64 = r22.s64 + -212;
  r31.u64 = REX_LOAD_U32(r30.u32 + r10.u32);
  r29.u64 = r31.u64;
  cr6.compare<uint64_t>(r31.u64, r11.u64, xer);
  if (!cr6.gt) goto loc_8283293C;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_8283293C:
  r10.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r11.u64 = r11.u64 - r29.u64;
  r8.s64 = r22.s64 + -236;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r7.u64 = REX_LOAD_U32(r10.u32 + r21.u32);
  r5.u64 = __builtin_rotateleft32(r9.u32, 0);
  r9.u64 = REX_LOAD_U32(r30.u32 + r8.u32);
  r10.u64 = r7.u64 & r5.u64;
  r10.u64 = r9.u64 + r10.u64;
  goto loc_82832AA0;
loc_82832964:
  cr6.compare<uint64_t>(r11.u64, 4, xer);
  if (!cr6.lt) goto loc_82832984;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832984:
  r11.s64 = r11.s64 + -4;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r10.u64 = r10.u32 & 0xF;
  r31.s64 = r10.s64 + 4;
  cr6.compare<int32_t>(r31.s32, 19, xer);
  if (!cr6.eq) goto loc_82832A10;
  cr6.compare<uint64_t>(r11.u64, 2, xer);
  if (!cr6.lt) goto loc_828329C0;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_828329C0:
  r11.s64 = r11.s64 + -2;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r10.u64 = r10.u32 & 0x3;
  r31.s64 = r10.s64 + 19;
  cr6.compare<int32_t>(r31.s32, 22, xer);
  if (!cr6.eq) goto loc_82832A10;
  cr6.compare<uint64_t>(r11.u64, 3, xer);
  if (!cr6.lt) goto loc_828329FC;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_828329FC:
  r11.s64 = r11.s64 + -3;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r10.u64 = r10.u32 & 0x7;
  r31.s64 = r10.s64 + 22;
loc_82832A10:
  r10.u64 = r31.u8 & 0x20 ? 0 : (r25.u32 << (r31.u8 & 0x3F));
  r30.s64 = 0;
  r28.s64 = r10.s64 + 2;
  cr6.compare<uint32_t>(r31.u32, 16, xer);
  if (!cr6.gt) goto loc_82832A5C;
  cr6.compare<uint64_t>(r11.u64, 16, xer);
  if (!cr6.lt) goto loc_82832A44;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832A44:
  r11.s64 = r11.s64 + -16;
  r31.s64 = r31.s64 + -16;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r9.u64 = r10.u32 & 0xFFFF;
  r30.u64 = r31.u8 & 0x20 ? 0 : (r9.u32 << (r31.u8 & 0x3F));
loc_82832A5C:
  r29.u64 = r31.u64 & 0xFFFFFFFF;
  cr6.compare<uint64_t>(r29.u64, r11.u64, xer);
  if (!cr6.gt) goto loc_82832A80;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832A80:
  r10.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r11.u64 = r11.u64 - r29.u64;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r8.u64 = REX_LOAD_U32(r10.u32 + r21.u32);
  r7.u64 = __builtin_rotateleft32(r9.u32, 0);
  r5.u64 = r8.u64 & r7.u64;
  r10.u64 = r5.u64 | r30.u64;
  r10.u64 = r10.u64 + r28.u64;
loc_82832AA0:
  s88 = r11.u64;
loc_82832AA4:
  r8.u64 = r20.u8 & 0x20 ? 0 : (r10.u32 << (r20.u8 & 0x3F));
loc_82832AA8:
  r9.u64 = r8.u64 ^ r26.u64;
  r10.s64 = -2113339392;
  cr6.compare<int32_t>(r27.s32, 0, xer);
  r28.u64 = r9.u64 - r26.u64;
  r20.s64 = r10.s64 + -28056;
  if (!cr6.eq) goto loc_82832B64;
  cr6.compare<uint64_t>(r11.u64, 4, xer);
  if (!cr6.lt) goto loc_82832AE0;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832AE0:
  r10.s64 = r11.s64 + -4;
  r9.s64 = r22.s64 + -188;
  r8.u64 = r10.u8 & 0x40 ? 0 : (r6.u64 >> (r10.u8 & 0x7F));
  r4.u64 = __builtin_rotateleft64(r8.u32 | (r8.u64 << 32), 2) & 0x3C;
  r5.s64 = r22.s64 + -124;
  r3.s64 = r22.s64 + -60;
  r10.u64 = REX_LOAD_U32(r4.u32 + r9.u32);
  r9.u64 = REX_LOAD_U32(r4.u32 + r5.u32);
  r8.u64 = __builtin_rotateleft64(r10.u32 | (r10.u64 << 32), 2) & 0xFFFFFFFC;
  r11.u64 = r11.u64 - r9.u64;
  s88 = r11.u64;
  r31.u64 = REX_LOAD_U32(r8.u32 + r20.u32);
  r30.u64 = REX_LOAD_U32(r8.u32 + r3.u32);
  cr6.compare<int32_t>(r31.s32, 0, xer);
  if (cr6.eq) goto loc_82832B60;
  r29.u64 = r31.u64 & 0xFFFFFFFF;
  cr6.compare<uint64_t>(r29.u64, r11.u64, xer);
  if (!cr6.gt) goto loc_82832B40;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832B40:
  r11.u64 = r11.u64 - r29.u64;
  r10.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r8.u64 = REX_LOAD_U32(r10.u32 + r21.u32);
  r7.u64 = __builtin_rotateleft32(r9.u32, 0);
  r10.u64 = r7.u64 & r8.u64;
  r30.u64 = r10.u64 + r30.u64;
loc_82832B60:
  r25.s64 = r30.s64 + 1;
loc_82832B64:
  r9.u64 = r25.u32 & 0xF;
  r10.u64 = __builtin_rotateleft64(r9.u32 | (r9.u64 << 32), 3) & 0xFFFFFFF8;
  cr6.compare<int32_t>(r9.s32, 0, xer);
  r10.u64 = r10.u64 + r19.u64;
  r8.u64 = REX_LOAD_U32(r10.u32 + 4);
  r5.u64 = __builtin_rotateleft64(r8.u32 | (r8.u64 << 32), 1) & 0xFFFFFFFE;
  REX_STORE_U16(r5.u32 + r14.u32, r28.u16);
  if (cr6.eq) goto loc_82832BB8;
  r7.u64 = REX_LOAD_U32(r10.u32 + 0);
  r5.u64 = REX_LOAD_U32(r10.u32 + -8);
  r4.s64 = r7.s64 + 1;
  cr6.compare<uint32_t>(r4.u32, r5.u32, xer);
  if (!cr6.gt) goto loc_82832BB8;
  r3.u64 = REX_LOAD_U32(r10.u32 + -4);
  r5.u64 = __builtin_rotateleft32(r5.u32, 0);
  r4.s64 = r7.s64 + 1;
  REX_STORE_U32(r10.u32 + -4, r8.u32);
  REX_STORE_U32(r10.u32 + 0, r5.u32);
  REX_STORE_U32(r10.u32 + -8, r4.u32);
  REX_STORE_U32(r10.u32 + 4, r3.u32);
  goto loc_82832BC4;
loc_82832BB8:
  r8.u64 = REX_LOAD_U32(r10.u32 + 0);
  r8.s64 = r8.s64 + 1;
  REX_STORE_U32(r10.u32 + 0, r8.u32);
loc_82832BC4:
  r10.s64 = r9.s64 + 1;
  r19.s64 = 1;
  r26.u64 = r10.u32 & 0xF;
  cr6.compare<int32_t>(r24.s32, 0, xer);
  if (cr6.eq) goto loc_82833244;
  r10.s64 = -2113339392;
  r25.s64 = r10.s64 + -28116;
loc_82832BE0:
  r10.u64 = r24.u32 & 0x1;
  cr6.compare<int32_t>(r10.s32, 0, xer);
  if (!cr6.eq) goto loc_82832D28;
  xer.ca = r26.u32 <= 15;
  r31.u64 = static_cast<uint64_t>(15) - r26.u64;
  cr6.compare<int32_t>(r31.s32, 5, xer);
  if (cr6.lt) goto loc_82832CB4;
  cr6.compare<uint64_t>(r11.u64, 4, xer);
  if (!cr6.lt) goto loc_82832C18;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832C18:
  r9.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r10.s64 = r11.s64 + -4;
  r5.s64 = r22.s64 + -188;
  r8.u64 = r10.u8 & 0x40 ? 0 : (r6.u64 >> (r10.u8 & 0x7F));
  r10.u64 = REX_LOAD_U32(r9.u32 + r25.u32);
  r4.u64 = __builtin_rotateleft64(r8.u32 | (r8.u64 << 32), 2) & 0x3C;
  r3.s64 = r22.s64 + -124;
  r9.u64 = __builtin_rotateleft64(r10.u32 | (r10.u64 << 32), 2) & 0xFFFFFFFC;
  r8.s64 = r22.s64 + -60;
  r9.u64 = r10.u64 + r9.u64;
  r10.u64 = REX_LOAD_U32(r4.u32 + r5.u32);
  r7.u64 = REX_LOAD_U32(r4.u32 + r3.u32);
  r10.u64 = r9.u64 + r10.u64;
  r11.u64 = r11.u64 - r7.u64;
  r5.u64 = __builtin_rotateleft64(r10.u32 | (r10.u64 << 32), 2) & 0xFFFFFFFC;
  s88 = r11.u64;
  r31.u64 = REX_LOAD_U32(r5.u32 + r20.u32);
  r30.u64 = REX_LOAD_U32(r5.u32 + r8.u32);
  cr6.compare<int32_t>(r31.s32, 0, xer);
  if (cr6.eq) goto loc_82832CAC;
  r29.u64 = r31.u64 & 0xFFFFFFFF;
  cr6.compare<uint64_t>(r29.u64, r11.u64, xer);
  if (!cr6.gt) goto loc_82832C8C;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832C8C:
  r11.u64 = r11.u64 - r29.u64;
  r10.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r8.u64 = REX_LOAD_U32(r10.u32 + r21.u32);
  r7.u64 = __builtin_rotateleft32(r9.u32, 0);
  r10.u64 = r7.u64 & r8.u64;
  r30.u64 = r10.u64 + r30.u64;
loc_82832CAC:
  r26.u64 = r30.u64 + r26.u64;
  goto loc_82832D20;
loc_82832CB4:
  r30.s64 = r31.s64 + -1;
  r29.u64 = r30.u64 & 0xFFFFFFFF;
  cr6.compare<uint64_t>(r29.u64, r11.u64, xer);
  if (!cr6.gt) goto loc_82832CDC;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832CDC:
  r10.u64 = r11.u64 - r29.u64;
  r9.u64 = __builtin_rotateleft64(r30.u32 | (r30.u64 << 32), 2) & 0xFFFFFFFC;
  r8.u64 = r10.u8 & 0x40 ? 0 : (r6.u64 >> (r10.u8 & 0x7F));
  r7.u64 = REX_LOAD_U32(r9.u32 + r21.u32);
  r5.u64 = __builtin_rotateleft32(r8.u32, 0);
  r9.s64 = r31.s64 + -1;
  r4.u64 = ~(r5.u64 & r7.u64);
  r3.u64 = __builtin_rotateleft64(r4.u32 | (r4.u64 << 32), 2) & 0x1C;
  r10.u64 = REX_LOAD_U32(r3.u32 + r22.u32);
  r10.u64 = r10.u64 + r31.u64;
  cr6.compare<int32_t>(r10.s32, r9.s32, xer);
  if (!cr6.lt) goto loc_82832D10;
  r9.u64 = r10.u64;
loc_82832D10:
  r9.u64 = r9.u64 & 0xFFFFFFFF;
  r26.u64 = r10.u64 + r26.u64;
  r11.u64 = r11.u64 - r9.u64;
  s88 = r11.u64;
loc_82832D20:
  cr6.compare<int32_t>(r26.s32, 16, xer);
  if (!cr6.lt) goto loc_82833258;
loc_82832D28:
  r19.s64 = r19.s64 + 1;
  cr6.compare<int32_t>(r26.s32, 14, xer);
  if (!cr6.lt) goto loc_82832DF0;
  r10.u64 = s80;
  cr6.compare<uint64_t>(r11.u64, 5, xer);
  r10.u64 = r18.u64 + r10.u64;
  r9.s64 = r10.s64 + 1;
  r10.u64 = __builtin_rotateleft64(r9.u32 | (r9.u64 << 32), 6) & 0xFFFFFFC0;
  r31.u64 = r10.u64 + r16.u64;
  r30.u64 = REX_LOAD_U32(r31.u32 + 4);
  if (!cr6.lt) goto loc_82832D6C;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832D6C:
  r10.s64 = r11.s64 + -5;
  r8.u64 = REX_LOAD_U32(r31.u32 + 8);
  r5.u64 = REX_LOAD_U32(r31.u32 + 12);
  r4.u64 = r10.u8 & 0x40 ? 0 : (r6.u64 >> (r10.u8 & 0x7F));
  r9.u64 = REX_LOAD_U32(r31.u32 + 28);
  r3.u64 = __builtin_rotateleft64(r4.u32 | (r4.u64 << 32), 1) & 0x3E;
  r7.u64 = REX_LOAD_U32(r31.u32 + 32);
  r10.u64 = REX_LOAD_U16(r3.u32 + r30.u32);
  r4.s64 = r10.s16;
  xer.ca = (r4.s32 < 0) & ((r4.u32 & 0x7) != 0);
  r30.s64 = r4.s32 >> 3;
  r3.u64 = r4.u64 & 0x7;
  r10.u64 = __builtin_rotateleft64(r30.u32 | (r30.u64 << 32), 2) & 0xFFFFFFFC;
  r11.u64 = r11.u64 - r3.u64;
  s88 = r11.u64;
  cr6.compare<uint64_t>(r11.u64, 1, xer);
  r8.u64 = REX_LOAD_U32(r8.u32 + r10.u32);
  r10.u64 = REX_LOAD_U32(r5.u32 + r10.u32);
  r9.u64 = r8.u64 + r9.u64;
  r8.u64 = r10.u64 + r7.u64;
  REX_STORE_U32(r31.u32 + 28, r9.u32);
  REX_STORE_U32(r31.u32 + 32, r8.u32);
  if (!cr6.lt) goto loc_82832DDC;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832DDC:
  r11.s64 = r11.s64 + -1;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r9.u64 = r10.u32 & 0x1;
  r27.s64 = static_cast<int64_t>(-r9.u64);
  goto loc_82832F14;
loc_82832DF0:
  if (!cr6.eq) goto loc_82832EDC;
  cr6.compare<uint64_t>(r11.u64, 1, xer);
  if (!cr6.lt) goto loc_82832E14;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832E14:
  r11.s64 = r11.s64 + -1;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r9.u64 = r10.u32 & 0x1;
  cr6.compare<uint32_t>(r9.u32, 0, xer);
  if (!cr6.eq) goto loc_82832E34;
  r30.s64 = 0;
  goto loc_82832EA8;
loc_82832E34:
  cr6.compare<uint64_t>(r11.u64, 1, xer);
  if (!cr6.lt) goto loc_82832E54;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832E54:
  r11.s64 = r11.s64 + -1;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r9.u64 = r10.u32 & 0x1;
  cr6.compare<uint32_t>(r9.u32, 0, xer);
  if (!cr6.eq) goto loc_82832E74;
  r30.s64 = 2;
  goto loc_82832EA8;
loc_82832E74:
  cr6.compare<uint64_t>(r11.u64, 1, xer);
  if (!cr6.lt) goto loc_82832E94;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832E94:
  r11.s64 = r11.s64 + -1;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r10.u64 = __builtin_rotateleft64(r10.u32 | (r10.u64 << 32), 1) & 0x2;
  r30.s64 = r10.s64 + 1;
loc_82832EA8:
  cr6.compare<uint64_t>(r11.u64, 1, xer);
  if (!cr6.lt) goto loc_82832DDC;
  refill();
  r11.u64 = s88;
  r6.u64 = s96;
  r11.s64 = r11.s64 + -1;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r9.u64 = r10.u32 & 0x1;
  r27.s64 = static_cast<int64_t>(-r9.u64);
  goto loc_82832F14;
loc_82832EDC:
  cr6.compare<uint64_t>(r11.u64, 2, xer);
  if (!cr6.lt) goto loc_82832EFC;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832EFC:
  r11.s64 = r11.s64 + -2;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r9.u64 = r10.u32 & 0x3;
  r8.u64 = r9.u32 & 0x1;
  xer.ca = (r9.s32 < 0) & ((r9.u32 & 0x1) != 0);
  r30.s64 = r9.s32 >> 1;
  r27.s64 = static_cast<int64_t>(-r8.u64);
loc_82832F14:
  xer.ca = (r30.s32 < 0) & ((r30.u32 & 0x1) != 0);
  r24.s64 = r30.s32 >> 1;
  s88 = r11.u64;
  r9.u64 = r30.u32 & 0x1;
  r18.u64 = r18.u64 & r24.u64;
  r10.u64 = r15.u64;
  cr6.compare<int32_t>(r9.s32, 0, xer);
  if (cr6.eq) goto loc_828331CC;
  r10.s64 = r18.s64 + 6;
  cr6.compare<uint64_t>(r11.u64, 5, xer);
  r10.u64 = __builtin_rotateleft64(r10.u32 | (r10.u64 << 32), 6) & 0xFFFFFFC0;
  r29.u64 = r10.u64 + r16.u64;
  r30.u64 = REX_LOAD_U32(r29.u32 + 4);
  if (!cr6.lt) goto loc_82832F60;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82832F60:
  r10.s64 = r11.s64 + -5;
  r9.u64 = r10.u8 & 0x40 ? 0 : (r6.u64 >> (r10.u8 & 0x7F));
  r8.u64 = __builtin_rotateleft64(r9.u32 | (r9.u64 << 32), 1) & 0x3E;
  r7.u64 = REX_LOAD_U16(r8.u32 + r30.u32);
  r31.s64 = r7.s16;
  cr6.compare<int32_t>(r31.s32, 0, xer);
  if (cr6.lt) goto loc_82832F8C;
  r10.u64 = r31.u64 & 0x7;
  xer.ca = (r31.s32 < 0) & ((r31.u32 & 0x7) != 0);
  r31.s64 = r31.s32 >> 3;
  r11.u64 = r11.u64 - r10.u64;
  goto loc_82832FF8;
loc_82832F8C:
  r8.u64 = r10.u64;
  s88 = r10.u64;
  cr6.compare<uint64_t>(r10.u64, 16, xer);
  if (!cr6.lt) goto loc_82832FB4;
  refill();
  r6.u64 = s96;
  r8.u64 = s88;
loc_82832FB4:
  r11.s64 = r8.s64 + -16;
  r10.s64 = 0;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r11.u64 = r9.u32 & 0xFFFF;
loc_82832FC4:
  r11.u64 = __builtin_rotateleft64(r11.u32 | (r11.u64 << 32), 1) & 0xFFFFFFFE;
  r10.s64 = r10.s64 + 1;
  xer.ca = (r11.s32 < 0) & ((r11.u32 & 0xFFFF) != 0);
  r9.s64 = r11.s32 >> 16;
  r9.u64 = r9.u32 & 0x1;
  r7.u64 = r9.u64 + r31.u64;
  r5.u64 = r7.u64 + r17.u64;
  r4.u64 = __builtin_rotateleft64(r5.u32 | (r5.u64 << 32), 1) & 0xFFFFFFFE;
  r3.u64 = REX_LOAD_U16(r4.u32 + r30.u32);
  r31.s64 = r3.s16;
  cr6.compare<int32_t>(r31.s32, 0, xer);
  if (cr6.lt) goto loc_82832FC4;
  r11.u64 = r10.u64 & 0xFFFFFFFF;
  r11.u64 = r8.u64 - r11.u64;
loc_82832FF8:
  r10.u64 = REX_LOAD_U32(r29.u32 + 8);
  r30.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r9.u64 = REX_LOAD_U32(r29.u32 + 28);
  cr6.compare<int32_t>(r31.s32, 2, xer);
  s88 = r11.u64;
  r10.u64 = REX_LOAD_U32(r10.u32 + r30.u32);
  r9.u64 = r10.u64 + r9.u64;
  REX_STORE_U32(r29.u32 + 28, r9.u32);
  if (!cr6.lt) goto loc_82833024;
  r10.s64 = r31.s64 + 2;
  goto loc_828331C4;
loc_82833024:
  cr6.compare<int32_t>(r31.s32, 6, xer);
  if (!cr6.lt) goto loc_82833080;
  r10.s64 = r22.s64 + -212;
  r31.u64 = REX_LOAD_U32(r30.u32 + r10.u32);
  r29.u64 = r31.u64;
  cr6.compare<uint64_t>(r31.u64, r11.u64, xer);
  if (!cr6.gt) goto loc_82833058;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82833058:
  r10.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r11.u64 = r11.u64 - r29.u64;
  r8.s64 = r22.s64 + -236;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r7.u64 = REX_LOAD_U32(r10.u32 + r21.u32);
  r5.u64 = __builtin_rotateleft32(r9.u32, 0);
  r10.u64 = REX_LOAD_U32(r30.u32 + r8.u32);
  r9.u64 = r5.u64 & r7.u64;
  r10.u64 = r10.u64 + r9.u64;
  goto loc_828331C0;
loc_82833080:
  cr6.compare<uint64_t>(r11.u64, 4, xer);
  if (!cr6.lt) goto loc_828330A0;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_828330A0:
  r11.s64 = r11.s64 + -4;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r10.u64 = r10.u32 & 0xF;
  r31.s64 = r10.s64 + 4;
  cr6.compare<int32_t>(r31.s32, 19, xer);
  if (!cr6.eq) goto loc_8283312C;
  cr6.compare<uint64_t>(r11.u64, 2, xer);
  if (!cr6.lt) goto loc_828330DC;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_828330DC:
  r11.s64 = r11.s64 + -2;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r10.u64 = r10.u32 & 0x3;
  r31.s64 = r10.s64 + 19;
  cr6.compare<int32_t>(r31.s32, 22, xer);
  if (!cr6.eq) goto loc_8283312C;
  cr6.compare<uint64_t>(r11.u64, 3, xer);
  if (!cr6.lt) goto loc_82833118;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82833118:
  r11.s64 = r11.s64 + -3;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r10.u64 = r10.u32 & 0x7;
  r31.s64 = r10.s64 + 22;
loc_8283312C:
  r10.s64 = 1;
  r30.s64 = 0;
  r10.u64 = r31.u8 & 0x20 ? 0 : (r10.u32 << (r31.u8 & 0x3F));
  r28.s64 = r10.s64 + 2;
  cr6.compare<uint32_t>(r31.u32, 16, xer);
  if (!cr6.gt) goto loc_8283317C;
  cr6.compare<uint64_t>(r11.u64, 16, xer);
  if (!cr6.lt) goto loc_82833164;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_82833164:
  r11.s64 = r11.s64 + -16;
  r31.s64 = r31.s64 + -16;
  r10.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  s88 = r11.u64;
  r9.u64 = r10.u32 & 0xFFFF;
  r30.u64 = r31.u8 & 0x20 ? 0 : (r9.u32 << (r31.u8 & 0x3F));
loc_8283317C:
  r29.u64 = r31.u64 & 0xFFFFFFFF;
  cr6.compare<uint64_t>(r29.u64, r11.u64, xer);
  if (!cr6.gt) goto loc_828331A0;
  refill();
  r6.u64 = s96;
  r11.u64 = s88;
loc_828331A0:
  r10.u64 = __builtin_rotateleft64(r31.u32 | (r31.u64 << 32), 2) & 0xFFFFFFFC;
  r11.u64 = r11.u64 - r29.u64;
  r9.u64 = r11.u8 & 0x40 ? 0 : (r6.u64 >> (r11.u8 & 0x7F));
  r8.u64 = REX_LOAD_U32(r10.u32 + r21.u32);
  r7.u64 = __builtin_rotateleft32(r9.u32, 0);
  r5.u64 = r7.u64 & r8.u64;
  r10.u64 = r5.u64 | r30.u64;
  r10.u64 = r10.u64 + r28.u64;
loc_828331C0:
  s88 = r11.u64;
loc_828331C4:
  r9.u64 = s308;
  r10.u64 = r9.u8 & 0x20 ? 0 : (r10.u32 << (r9.u8 & 0x3F));
loc_828331CC:
  r8.u64 = s292;
  r9.u64 = __builtin_rotateleft64(r26.u32 | (r26.u64 << 32), 3) & 0xFFFFFFF8;
  r7.u64 = r10.u64 ^ r27.u64;
  r10.u64 = r9.u64 + r8.u64;
  r5.u64 = r7.u64 - r27.u64;
  cr6.compare<int32_t>(r26.s32, 0, xer);
  r9.u64 = REX_LOAD_U32(r10.u32 + 4);
  r3.u64 = __builtin_rotateleft64(r9.u32 | (r9.u64 << 32), 1) & 0xFFFFFFFE;
  REX_STORE_U16(r3.u32 + r14.u32, r5.u16);
  if (cr6.eq) goto loc_82833228;
  r8.u64 = REX_LOAD_U32(r10.u32 + 0);
  r7.u64 = REX_LOAD_U32(r10.u32 + -8);
  r5.s64 = r8.s64 + 1;
  cr6.compare<uint32_t>(r5.u32, r7.u32, xer);
  if (!cr6.gt) goto loc_82833228;
  r4.u64 = REX_LOAD_U32(r10.u32 + -4);
  r7.u64 = __builtin_rotateleft32(r7.u32, 0);
  r5.s64 = r8.s64 + 1;
  REX_STORE_U32(r10.u32 + -4, r9.u32);
  REX_STORE_U32(r10.u32 + 0, r7.u32);
  REX_STORE_U32(r10.u32 + -8, r5.u32);
  REX_STORE_U32(r10.u32 + 4, r4.u32);
  goto loc_82833234;
loc_82833228:
  r9.u64 = REX_LOAD_U32(r10.u32 + 0);
  r9.s64 = r9.s64 + 1;
  REX_STORE_U32(r10.u32 + 0, r9.u32);
loc_82833234:
  r10.s64 = r26.s64 + 1;
  cr6.compare<int32_t>(r24.s32, 0, xer);
  r26.u64 = r10.u32 & 0xF;
  if (!cr6.eq) goto loc_82832BE0;
loc_82833244:
  REX_STORE_U64(r23.u32 + 0, r6.u64);
  r3.u64 = r19.u64;
  REX_STORE_U64(r23.u32 + 8, r11.u64);
  flush_bs(); ctx.r3 = r3; return;
loc_82833258:
  r3.s64 = 16;
  flush_bs(); ctx.r3 = r3; return;
}
