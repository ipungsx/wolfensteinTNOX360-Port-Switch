// Remap the Switch NRO (.text/.rodata/.data) onto 2 MB-aligned physical backing so Horizon's MMU
// uses 2 MB L2 block descriptors instead of ~12,000 4 KB pages (eliminates Cortex-A57 iTLB thrashing).
// Technique adapted from tlou-nx (base/platform/switch/code_switch.c & code_switch.S).

#if defined(__SWITCH__)

#include <fcntl.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>
#include <unistd.h>

extern "C" {
extern char _start[];
extern const char wtno_switch_swap[];
extern const char wtno_switch_swap_end[];
}

namespace {

constexpr const char* kUnfinishedMarker = "sdmc:/switch/wtno-nx/pages-unfinished";
constexpr uint64_t kPage = 0x1000ULL;
constexpr uint64_t kChunk = 2ULL << 20;  // 2 MB L2 block alignment
constexpr uint32_t kMaxParts = 8;
constexpr uint32_t kPasses = 3;
constexpr uint32_t kLines = 63;

struct Part {
  uint64_t at;
  uint64_t from;
  uint64_t to;
  uint64_t size;
  uint64_t access;
};

struct Swapped {
  uint64_t result;
  uint64_t left;
};

using SwapFn = Swapped (*)(const Part* parts, uint64_t count, Handle process);

char g_report[256] = "2MB large pages: not attempted";

// Position-independent ARM64 trampoline copied into a separate RX code page while .text is unmapped
// and remapped onto 2 MB-aligned backing. Rolls back cleanly if any SVC fails.
__asm__(
    ".section .rodata.wtno_switch_swap, \"a\", %progbits\n"
    ".p2align 3\n"
    ".globl wtno_switch_swap\n"
    ".globl wtno_switch_swap_end\n"
    "wtno_switch_swap:\n"
    "  stp x19, x20, [sp, #-32]!\n"
    "  stp x21, x22, [sp, #16]\n"
    "  mov x19, x0\n"
    "  mov x20, x1\n"
    "  mov w21, w2\n"
    "1:\n"
    "  mov w22, wzr\n"
    "  cbz x20, 5f\n"
    "  mov w0, w21\n"
    "  ldr x1, [x19]\n"
    "  ldr x2, [x19, #8]\n"
    "  ldr x3, [x19, #24]\n"
    "  svc 0x78\n"  // svcUnmapProcessCodeMemory(process, at, from, size)
    "  mov w22, w0\n"
    "  cbnz w0, 5f\n"
    "  mov w0, w21\n"
    "  ldr x1, [x19]\n"
    "  ldr x2, [x19, #16]\n"
    "  ldr x3, [x19, #24]\n"
    "  svc 0x77\n"  // svcMapProcessCodeMemory(process, at, to, size)
    "  mov w22, w0\n"
    "  cbnz w0, 3f\n"
    "  mov w0, w21\n"
    "  ldr x1, [x19]\n"
    "  ldp x2, x3, [x19, #24]\n"
    "  svc 0x73\n"  // svcSetProcessMemoryPermission(process, at, size, access)
    "  mov w22, w0\n"
    "  cbnz w0, 2f\n"
    "  add x19, x19, #40\n"
    "  sub x20, x20, #1\n"
    "  b 1b\n"
    "2:\n"
    "  mov w0, w21\n"
    "  ldr x1, [x19]\n"
    "  ldr x2, [x19, #16]\n"
    "  ldr x3, [x19, #24]\n"
    "  svc 0x78\n"
    "  cbnz w0, 4f\n"
    "3:\n"
    "  mov w0, w21\n"
    "  ldr x1, [x19]\n"
    "  ldr x2, [x19, #8]\n"
    "  ldr x3, [x19, #24]\n"
    "  svc 0x77\n"
    "  cbnz w0, 4f\n"
    "  mov w0, w21\n"
    "  ldr x1, [x19]\n"
    "  ldp x2, x3, [x19, #24]\n"
    "  svc 0x73\n"
    "  cbz w0, 5f\n"
    "4:\n"
    "  brk 0\n"
    "5:\n"
    "  mov w0, w22\n"
    "  mov x1, x20\n"
    "  ldp x21, x22, [sp, #16]\n"
    "  ldp x19, x20, [sp], #32\n"
    "  ret\n"
    "wtno_switch_swap_end:\n");

void SetReport(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g_report, sizeof(g_report), fmt, ap);
  va_end(ap);
}

uint64_t ProgramSize() {
  const auto* header = reinterpret_cast<const NroHeader*>(_start + sizeof(NroStart));
  const NroSegment* data = &header->segments[2];
  return data->file_off + ((uint64_t(data->size) + header->bss_size + kPage - 1) & ~(kPage - 1));
}

uint32_t FindParts(Part* parts, uint64_t from, uint64_t to, uint64_t size) {
  const uint64_t start = reinterpret_cast<uint64_t>(_start);
  const uint64_t end = start + size;
  uint32_t count = 0;
  u32 page_info = 0;
  for (uint64_t at = start; at < end; ++count) {
    MemoryInfo about{};
    if (count == kMaxParts || R_FAILED(svcQueryMemory(&about, &page_info, at)) ||
        (about.type != MemType_ModuleCodeStatic && about.type != MemType_ModuleCodeMutable)) {
      return 0;
    }
    const uint64_t next = (about.addr + about.size < end) ? (about.addr + about.size) : end;
    parts[count] = Part{at, from + (at - start), to + (at - start), next - at, about.perm};
    at = next;
  }
  return count;
}

uint32_t MeasureFarReadNs(uint64_t from, uint64_t size) {
  const uint64_t total_pages = size / kPage;
  if (total_pages < 2) return 0;
  const uint64_t pages = 1ULL << (63 - __builtin_clzll(total_pages));
  uint64_t best = UINT64_MAX;
  for (uint32_t pass = 0; pass < kPasses; ++pass) {
    const uint64_t began = armGetSystemTick();
    uint64_t page = 1;
    for (uint64_t k = 0; k < pages; ++k) {
      uint64_t word = *reinterpret_cast<const volatile uint64_t*>(from + page * kPage + (page % kLines) * 64);
      __asm__ volatile("eor %0, %0, %0" : "+r"(word));
      page = (page * 0x2C9DULL + 0x3619ULL + word) & (pages - 1);
    }
    const uint64_t spent = armGetSystemTick() - began;
    if (spent < best) best = spent;
  }
  return static_cast<uint32_t>(armTicksToNs(best) / pages);
}

Swapped SwapParts(const Part* parts, uint32_t count, uint64_t tramp_backing, Handle process) {
  const size_t tramp_sz = static_cast<size_t>(wtno_switch_swap_end - wtno_switch_swap);
  if (tramp_sz > kPage) return Swapped{0xFFFFFFFFULL, count};
  memcpy(reinterpret_cast<void*>(tramp_backing), wtno_switch_swap, tramp_sz);
  armDCacheFlush(reinterpret_cast<void*>(tramp_backing), kPage);

  virtmemLock();
  void* at = virtmemFindCodeMemory(kPage, kPage);
  const Result map_rc = svcMapProcessCodeMemory(process, reinterpret_cast<uint64_t>(at), tramp_backing, kPage);
  virtmemUnlock();
  if (R_FAILED(map_rc)) return Swapped{uint64_t(map_rc), count};

  Swapped swapped{uint64_t(svcSetProcessMemoryPermission(process, reinterpret_cast<uint64_t>(at), kPage, Perm_Rx)),
                  count};
  if (R_SUCCEEDED(static_cast<Result>(swapped.result))) {
    for (uint32_t k = 0; k < count; ++k) {
      memcpy(reinterpret_cast<void*>(parts[k].to), reinterpret_cast<const void*>(parts[k].at), parts[k].size);
      if (parts[k].access == Perm_Rx) {
        armDCacheFlush(reinterpret_cast<void*>(parts[k].to), parts[k].size);
      }
    }
    swapped = reinterpret_cast<SwapFn>(at)(parts, count, process);
  }
  svcUnmapProcessCodeMemory(process, reinterpret_cast<uint64_t>(at), tramp_backing, kPage);
  return swapped;
}

}  // namespace

extern "C" const char* WtnoLargePagesReport(void) { return g_report; }

extern "C" void WtnoSwitchEarlyInit(void) {
  const Handle process = envGetOwnProcessHandle();
  if (process == INVALID_HANDLE) {
    SetReport("2MB large pages: skipped (no own process handle)");
    return;
  }
  if (access(kUnfinishedMarker, F_OK) == 0) {
    SetReport("2MB large pages: skipped (previous attempt left %s)", kUnfinishedMarker);
    return;
  }

  const uint64_t start = reinterpret_cast<uint64_t>(_start);
  const uint64_t began = armGetSystemTick();
  const uint64_t size = ProgramSize();
  uint64_t from = 0;
  if (R_FAILED(svcGetInfo(&from, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0)) || from == 0) {
    SetReport("2MB large pages: skipped (HeapRegionAddress unavailable)");
    return;
  }

  const uint64_t phase = start & (kChunk - 1);
  const uint64_t alloc_size = (phase + size + kPage + kPage - 1) & ~(kPage - 1);
  void* const area = memalign(kChunk, static_cast<size_t>(alloc_size));
  if (!area) {
    SetReport("2MB large pages: skipped (memalign %llu MB failed)",
              static_cast<unsigned long long>(alloc_size >> 20));
    return;
  }

  const uint64_t to = reinterpret_cast<uint64_t>(area) + phase;
  Part parts[kMaxParts]{};
  const uint32_t count = FindParts(parts, from, to, size);
  if (count == 0) {
    free(area);
    SetReport("2MB large pages: skipped (unexpected NRO memory layout)");
    return;
  }

  const uint32_t before_ns = MeasureFarReadNs(start, size);
  const int fd = open(kUnfinishedMarker, O_CREAT | O_WRONLY, 0644);
  if (fd >= 0) close(fd);

  const Swapped swapped = SwapParts(parts, count, to + size, process);
  const uint32_t done = count - static_cast<uint32_t>(swapped.left);
  uint64_t code_bytes = 0;
  uint64_t data_bytes = 0;
  for (uint32_t k = 0; k < done; ++k) {
    if (parts[k].access == Perm_Rx) {
      code_bytes += parts[k].size;
    } else {
      data_bytes += parts[k].size;
    }
  }
  remove(kUnfinishedMarker);

  if (done == 0) {
    free(area);
    SetReport("2MB large pages: not moved (0/%u parts, rc=0x%llX)", count,
              static_cast<unsigned long long>(swapped.result));
    return;
  }

  const uint32_t after_ns = MeasureFarReadNs(start, size);
  const uint64_t ms = armTicksToNs(armGetSystemTick() - began) / 1000000ULL;
  SetReport("2MB large pages: moved %llu KB code + %llu KB data (%u/%u parts, rc=0x%llX); random page read %u ns -> %u ns (%llu ms)",
            static_cast<unsigned long long>(code_bytes >> 10),
            static_cast<unsigned long long>(data_bytes >> 10), done, count,
            static_cast<unsigned long long>(swapped.result), before_ns, after_ns,
            static_cast<unsigned long long>(ms));
}

#endif  // __SWITCH__
