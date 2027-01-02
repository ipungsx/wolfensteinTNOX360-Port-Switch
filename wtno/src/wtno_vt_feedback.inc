// Native C++ MegaTexture Virtual Texture feedback buffer scanner (sub_828120E8).
// #1 unhooked hotspot in v0.6.7 Switch profile (417.1 hits = 22.0/win across
// parallel job worker threads in wide-open areas and intense combat).
// Replaces 4x byte loads + 3x rlwinm + guest-RAM hash probes + recompiled
// quicksort with 1x u32 pixel load, 1-instruction adjacent-pixel fast-path,
// host L1-cache hash/chain tables, and native std::sort.

#include <algorithm>
#include <functional>

REX_EXTERN(__imp__sub_828120E8);
extern "C" REX_FUNC(sub_828120E8) {
  const uint32_t out_ptr = ctx.r3.u32;
  const uint32_t vt_table = ctx.r5.u32;
  const uint32_t fb_ptr = ctx.r6.u32;
  const uint32_t fb_width = ctx.r7.u32;
  const uint32_t fb_height = ctx.r8.u32;
  const uint32_t fb_row_stride = ctx.r9.u32;
  const uint32_t extra_ptr = ctx.r10.u32;
  const uint32_t extra_count = REX_LOAD_U32(ctx.r1.u32 + 84u);
  const uint8_t mip_flag = REX_LOAD_U8(ctx.r1.u32 + 95u);

  const uint32_t mip_mask = (mip_flag != 0u) ? 0u : 31u;
  const int32_t row_end = (fb_row_stride == 0u) ? 0 : static_cast<int32_t>(fb_height);

  // Host L1-hot tables (matches guest 1024-bucket / 2048-entry layout).
  uint16_t buckets[1024];
  std::memset(buckets, 0, sizeof(buckets));
  uint16_t next_idx[2048];
  uint16_t parent_idx[2048];
  uint64_t entries[2048];
  next_idx[0] = 0;
  parent_idx[0] = 0;

  // Cache 16 VT descriptor entries (max vt_id is 15) in host registers/stack.
  struct VtDesc {
    uint32_t max_mip;
    uint32_t min_mip;
    uint32_t size;
    uint16_t group;
    uint16_t base_prio;
  };
  VtDesc vts[16];
  for (uint32_t id = 1; id < 16u; ++id) {
    const uint32_t p = vt_table + (id << 4);
    vts[id].max_mip = REX_LOAD_U32(p + 0u);
    vts[id].min_mip = REX_LOAD_U32(p + 4u);
    vts[id].size = REX_LOAD_U32(p + 8u);
    vts[id].group = REX_LOAD_U16(p + 12u);
    vts[id].base_prio = REX_LOAD_U16(p + 14u);
  }

  uint16_t count = 0;
  uint16_t last_idx = 0;
  uint32_t prev_pix = 0xFFFFFFFFu;
  bool has_prev = false;

  uint64_t pend_key[16];
  uint32_t pend_bucket[16];

  for (int32_t row = -1; row < row_end; ++row) {
    const uint32_t row_addr =
        (row == -1) ? extra_ptr : (fb_ptr + static_cast<uint32_t>(row) * fb_row_stride);
    const uint32_t num_pix = (row == -1) ? extra_count : fb_width;
    if (num_pix == 0u) {
      continue;
    }

    const uint8_t* __restrict p = base + row_addr;
    bool hit_limit = false;

    for (uint32_t i = 0; i < num_pix; ++i, p += 4) {
      uint32_t pix;
      std::memcpy(&pix, p, 4);
      const uint32_t b3 = p[3];
      const uint32_t vt_id = b3 >> 4;
      if (vt_id == 0u) {
        continue;
      }

      // Fast path: identical adjacent feedback pixel (85%+ of pixels in open scenes).
      if (has_prev && pix == prev_pix) {
        uint16_t cur = last_idx;
        while (cur != 0u) {
          entries[cur - 1u] += (1ULL << 32);
          cur = parent_idx[cur];
        }
        continue;
      }

      const VtDesc& vt = vts[vt_id];
      if (vt.max_mip == 0u) {
        continue;
      }

      const uint32_t b2 = p[2];
      const uint32_t x = ((b2 & 0x0Fu) << 8) | static_cast<uint32_t>(p[0]);
      const uint32_t y = ((b2 & 0xF0u) << 4) | static_cast<uint32_t>(p[1]);
      if (x >= vt.size || y >= vt.size) {
        continue;
      }

      const uint32_t max_mip = (vt.max_mip > 16u) ? 16u : vt.max_mip;
      uint32_t mip = (b3 & 0x0Fu) & mip_mask;
      if (mip < vt.min_mip) {
        mip = vt.min_mip;
      } else if (mip > max_mip - 1u) {
        mip = max_mip - 1u;
      }

      prev_pix = pix;
      has_prev = true;

      if ((vt.size >> mip) == 0u) {
        continue;
      }

      uint32_t px = x >> mip;
      uint32_t py = y >> mip;
      uint32_t found_m = max_mip;
      uint16_t found_idx = 0;

      for (uint32_t m = mip; m < max_mip; ++m) {
        const uint32_t key32 =
            (((((vt_id << 4) | (m & 0xFu)) << 22) | ((py & 0x7FFu) << 11) | (px & 0x7FFu)) << 2);
        const uint32_t h_in = (m << 22) | (py << 11) | px;
        const uint32_t h1 = h_in * 1664525u + 1013904223u;
        const uint32_t t = (h1 >> 11) ^ h1;
        const uint32_t b = ((t >> 11) ^ h1) & 0x3FFu;

        pend_key[m] = static_cast<uint64_t>(key32);
        pend_bucket[m] = b;

        uint16_t cur = buckets[b];
        while (cur != 0u) {
          if ((entries[cur - 1u] & 0xFFFFFFFCULL) == static_cast<uint64_t>(key32)) {
            found_m = m;
            found_idx = cur;
            last_idx = cur;
            goto found_mip;
          }
          cur = next_idx[cur];
        }
        px >>= 1;
        py >>= 1;
      }

    found_mip:
      if (mip < found_m) {
        if (static_cast<uint32_t>(count) + 16u >= 2041u) {
          hit_limit = true;
          break;
        }
        const uint32_t extra_bit = (row == -1) ? 16u : 0u;
        const uint32_t p_top = ((vt.base_prio - mip + found_m + 1u) | extra_bit);
        uint32_t prio = p_top - 1u;
        uint16_t par = found_idx;

        for (int32_t m = static_cast<int32_t>(found_m) - 1; m >= static_cast<int32_t>(mip); --m) {
          const uint16_t new_id = static_cast<uint16_t>(count + 1u);
          const uint32_t b = pend_bucket[m];
          entries[count] = (static_cast<uint64_t>(prio) << 48) | (1ULL << 32) | pend_key[m];
          next_idx[new_id] = buckets[b];
          buckets[b] = new_id;
          parent_idx[new_id] = par;
          par = new_id;
          count = new_id;
          --prio;
        }
        last_idx = count;

        // Propagate priority upward to existing ancestors.
        uint32_t p_anc = p_top;
        uint16_t cur = found_idx;
        while (cur != 0u) {
          const uint64_t e = entries[cur - 1u];
          if (p_anc > ((e >> 48) & 0x1Fu)) {
            entries[cur - 1u] =
                (e & 0xFFE0FFFFFFFFFFFFULL) | (static_cast<uint64_t>(p_anc & 0xFFFFu) << 48);
          }
          ++p_anc;
          cur = parent_idx[cur];
        }
      }

      if (last_idx != 0u) {
        entries[last_idx - 1u] |= 1ULL;
      }
      for (uint16_t cur = parent_idx[last_idx]; cur != 0u; cur = parent_idx[cur]) {
        entries[cur - 1u] |= 2ULL;
      }
      for (uint16_t cur = found_idx; cur != 0u; cur = parent_idx[cur]) {
        entries[cur - 1u] += (1ULL << 32);
      }
    }

    if (hit_limit) {
      continue;
    }
  }

  // Write output header and per-group statistics.
  REX_STORE_U64(out_ptr + 0u, static_cast<uint64_t>(count));
  uint16_t stats[6][3] = {};
  for (uint32_t i = 0; i < count; ++i) {
    const uint64_t e = entries[i];
    const uint32_t vt_id = static_cast<uint32_t>((e >> 28) & 0xFu);
    const uint32_t grp = vts[vt_id].group;
    if (grp < 6u) {
      stats[grp][0] += 1u;
      stats[grp][1] += static_cast<uint16_t>(e & 1ULL);
      stats[grp][2] += static_cast<uint16_t>(((e >> 1) ^ 1ULL) & 1ULL);
    }
  }
  for (uint32_t g = 0; g < 6u; ++g) {
    const uint32_t sp = out_ptr + (g + 1u) * 8u;
    REX_STORE_U16(sp + 0u, stats[g][0]);
    REX_STORE_U16(sp + 2u, stats[g][1]);
    REX_STORE_U16(sp + 4u, stats[g][2]);
  }

  if (count > 0u) {
    for (uint32_t i = 0; i < count; ++i) {
      const uint64_t e = entries[i];
      const uint32_t p5 = static_cast<uint32_t>((e >> 48) & 0x1Fu);
      if (p5 != 0u && (p5 & 0x10u) == 0u) {
        const uint32_t pix_cnt = static_cast<uint32_t>((e >> 32) & 0xFFFFu);
        if (pix_cnt <= (1u << p5)) {
          entries[i] = e + 0xFFFF000000000000ULL;
        }
      }
    }
    if (count > 1u) {
      std::sort(entries, entries + count, std::greater<uint64_t>());
    }
    const uint32_t out_entries = out_ptr + 56u;
    for (uint32_t i = 0; i < count; ++i) {
      REX_STORE_U64(out_entries + i * 8u, entries[i]);
    }
  }
}
