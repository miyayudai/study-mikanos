#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ch19_exercises {

constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kPageMask4K = kPageSize4K - 1ULL;
constexpr uint64_t kEntriesPerTable = 512ULL;
constexpr uint64_t kAppImageBase = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kNonCanonicalHoleBytes = 0xFFFF'0000'0000'0000ULL;
constexpr uint64_t kSimPhysBase = 0x0000'0000'0010'0000ULL;
constexpr size_t kInvalidFrame = static_cast<size_t>(-1);

union LinearAddress4Level {
  uint64_t value;

  struct {
    uint64_t offset : 12;
    uint64_t page : 9;
    uint64_t dir : 9;
    uint64_t pdp : 9;
    uint64_t pml4 : 9;
    uint64_t sign_ext : 16;
  } __attribute__((packed)) parts;

  constexpr int Part(int level) const noexcept {
    switch (level) {
      case 0: return static_cast<int>(parts.offset);
      case 1: return static_cast<int>(parts.page);
      case 2: return static_cast<int>(parts.dir);
      case 3: return static_cast<int>(parts.pdp);
      case 4: return static_cast<int>(parts.pml4);
      default: return 0;
    }
  }

  constexpr void SetPart(int level, int v) noexcept {
    const auto uv = static_cast<uint64_t>(v) & 0x1FFULL;
    switch (level) {
      case 0: parts.offset = static_cast<uint64_t>(v) & 0xFFFULL; break;
      case 1: parts.page = uv; break;
      case 2: parts.dir = uv; break;
      case 3: parts.pdp = uv; break;
      case 4: parts.pml4 = uv; break;
      default: break;
    }
  }
};

union PageMapEntry {
  uint64_t data;

  struct {
    uint64_t present : 1;
    uint64_t writable : 1;
    uint64_t user : 1;
    uint64_t write_through : 1;
    uint64_t cache_disable : 1;
    uint64_t accessed : 1;
    uint64_t dirty : 1;
    uint64_t huge_page : 1;
    uint64_t global : 1;
    uint64_t avl : 3;
    uint64_t addr : 40;
    uint64_t avl_high : 11;
    uint64_t no_execute : 1;
  } __attribute__((packed)) bits;

  constexpr uint64_t PhysAddr() const noexcept {
    return bits.addr << 12;
  }

  constexpr void SetPhysAddr(uint64_t p) noexcept {
    bits.addr = (p >> 12) & ((1ULL << 40) - 1ULL);
  }
};

static_assert(sizeof(LinearAddress4Level) == 8);
static_assert(sizeof(PageMapEntry) == 8);

enum class ErrorCode {
  kSuccess = 0,
  kNoEnoughMemory,
  kInvalidFormat,
  kFrameTooSmall,
};

template <typename T>
struct WithError {
  T value;
  ErrorCode error;
};

struct PageTableNode {
  std::array<PageMapEntry, kEntriesPerTable> entries{};
};

constexpr bool IsCanonical48(uint64_t addr) noexcept {
  const uint64_t upper = addr >> 48;
  const uint64_t sign = (addr >> 47) & 1ULL;
  return sign ? (upper == 0xFFFFULL) : (upper == 0x0000ULL);
}

constexpr uint64_t OverlapBytes(uint64_t a_start, uint64_t a_size,
                                uint64_t b_start, uint64_t b_size) noexcept {
  const uint64_t a_end = a_start + a_size;
  const uint64_t b_end = b_start + b_size;
  const uint64_t lo = std::max(a_start, b_start);
  const uint64_t hi = std::min(a_end, b_end);
  return (hi > lo) ? (hi - lo) : 0ULL;
}

constexpr double EffectiveAccessTimeNs(double hit_rate, double t_tlb = 1.0,
                                       double t_mem = 80.0, int levels = 4) noexcept {
  return hit_rate * (t_tlb + t_mem) + (1.0 - hit_rate) * (t_tlb + (levels + 1) * t_mem);
}

constexpr uint64_t NumPagesDay19a(uint64_t memsz) noexcept {
  return (memsz + 4095ULL) / 4096ULL;
}

constexpr uint64_t NumPagesExact(uint64_t vaddr, uint64_t memsz) noexcept {
  if (memsz == 0) return 0ULL;
  const uint64_t first = vaddr & ~kPageMask4K;
  const uint64_t last = (vaddr + memsz - 1ULL) & ~kPageMask4K;
  return ((last - first) / kPageSize4K) + 1ULL;
}

struct FrameArena {
  size_t next_id = 1;
  size_t active_frames = 0;
  std::unordered_map<uint64_t, PageTableNode> tables;
  std::unordered_map<uint64_t, bool> data_frames;
  std::unordered_map<uint64_t, uint64_t> tlb;

  WithError<uint64_t> AllocTable() {
    const uint64_t pa = kSimPhysBase + next_id * kPageSize4K;
    ++next_id;
    ++active_frames;
    tables.emplace(pa, PageTableNode{});
    return {pa, ErrorCode::kSuccess};
  }

  WithError<uint64_t> AllocData() {
    const uint64_t pa = kSimPhysBase + next_id * kPageSize4K;
    ++next_id;
    ++active_frames;
    data_frames.emplace(pa, true);
    return {pa, ErrorCode::kSuccess};
  }

  void FreeFrame(uint64_t pa) {
    if (tables.erase(pa) > 0 || data_frames.erase(pa) > 0) {
      assert(active_frames > 0);
      --active_frames;
    } else {
      assert(false && "Double-free or invalid frame");
    }
  }
};

struct SetupResult {
  ErrorCode error = ErrorCode::kSuccess;
  size_t allocated_frames = 0;
  size_t reused_entries = 0;
};

WithError<uint64_t> SetNewPageMapIfNotPresent(FrameArena& arena, PageMapEntry& entry,
                                              SetupResult& stats) {
  if (entry.bits.present) {
    ++stats.reused_entries;
    return {entry.PhysAddr(), ErrorCode::kSuccess};
  }
  auto [child_pa, err] = arena.AllocTable();  // Column 19.2: structured binding
  if (err != ErrorCode::kSuccess) {
    return {0, err};
  }
  entry.data = 0;
  entry.bits.present = 1;
  entry.bits.writable = 1;
  entry.bits.user = 1;
  entry.SetPhysAddr(child_pa);
  ++stats.allocated_frames;
  return {child_pa, ErrorCode::kSuccess};
}

ErrorCode SetupPageMapRec(FrameArena& arena, uint64_t table_pa, int level,
                          LinearAddress4Level& addr, size_t& remain, SetupResult& stats) {
  auto& table = arena.tables.at(table_pa);
  while (remain > 0) {
    const int idx = addr.Part(level);
    if (level == 1) {
      auto& entry = table.entries[idx];
      if (!entry.bits.present) {
        auto [data_pa, err] = arena.AllocData();
        if (err != ErrorCode::kSuccess) return err;
        entry.data = 0;
        entry.bits.present = 1;
        entry.bits.writable = 1;
        entry.bits.user = 1;
        entry.SetPhysAddr(data_pa);
        ++stats.allocated_frames;
      } else {
        ++stats.reused_entries;
      }
      arena.tlb[addr.value & ~kPageMask4K] = entry.PhysAddr();
      --remain;
    } else {
      auto [child_pa, err] = SetNewPageMapIfNotPresent(arena, table.entries[idx], stats);
      if (err != ErrorCode::kSuccess) return err;
      err = SetupPageMapRec(arena, child_pa, level - 1, addr, remain, stats);
      if (err != ErrorCode::kSuccess) return err;
    }
    if (idx == 511) break;
    addr.SetPart(level, idx + 1);
    for (int lv = level - 1; lv >= 1; --lv) {
      addr.SetPart(lv, 0);
    }
  }
  return ErrorCode::kSuccess;
}

SetupResult SetupPageMaps(FrameArena& arena, uint64_t pml4_pa, uint64_t start_vaddr,
                          size_t num_4k_pages) {
  SetupResult stats{};
  LinearAddress4Level addr{start_vaddr & ~kPageMask4K};
  size_t remain = num_4k_pages;
  stats.error = SetupPageMapRec(arena, pml4_pa, 4, addr, remain, stats);
  assert(stats.error != ErrorCode::kSuccess || remain == 0);
  return stats;
}

size_t CleanPageMapRec(FrameArena& arena, uint64_t table_pa, int level) {
  size_t freed = 0;
  auto& table = arena.tables.at(table_pa);
  for (auto& entry : table.entries) {
    if (!entry.bits.present) continue;
    if (level > 1 && !entry.bits.huge_page) {
      freed += CleanPageMapRec(arena, entry.PhysAddr(), level - 1);
    } else if (level == 1) {
      arena.FreeFrame(entry.PhysAddr());
      ++freed;
    }
    entry.data = 0;
  }
  arena.FreeFrame(table_pa);
  return freed + 1;
}

size_t CleanPageMaps(FrameArena& arena, uint64_t pml4_pa, uint64_t vaddr) {
  LinearAddress4Level addr{vaddr};
  auto& pml4 = arena.tables.at(pml4_pa);
  auto& entry = pml4.entries[addr.Part(4)];
  if (!entry.bits.present) return 0;
  const size_t freed = CleanPageMapRec(arena, entry.PhysAddr(), 3);
  entry.data = 0;
  arena.tlb.clear();
  return freed;
}

}  // namespace ch19_exercises

int main() {
  using namespace ch19_exercises;

  // 19.1: Overlap collision count & P1 .bss check
  const std::array<std::pair<uint64_t, uint64_t>, 6> segs{{
      {0x0010'0000ULL, 0x0008'0000ULL},  // Kernel
      {0x0040'0000ULL, 0x0002'0000ULL},  // AppA @ 4MiB
      {0x0040'0000ULL, 0x0002'0000ULL},  // AppB @ 4MiB
      {0x0041'0000ULL, 0x0002'0000ULL},  // AppC @ 4MiB+64KiB
      {0x0000'0000ULL, 0x0000'2000ULL},  // rpn_d18 @ 0x0
      {0x0000'0000ULL, 0x0000'2000ULL},  // app2_d18 @ 0x0
  }};
  int collisions = 0;
  for (size_t i = 0; i < segs.size(); ++i) {
    for (size_t j = i + 1; j < segs.size(); ++j) {
      if (OverlapBytes(segs[i].first, segs[i].second, segs[j].first, segs[j].second) > 0) {
        ++collisions;
      }
    }
  }
  assert(collisions == 4);  // 3 among AppA/B/C + 1 between rpn_d18/app2_d18
  std::cout << "[19.1] Verified overlap math (sample pairs=" << collisions << ")\n";

  // 19.2: TLB EAT & Column 19.1 canonical checks
  assert(std::fabs(EffectiveAccessTimeNs(0.98) - 87.4) < 1e-6);
  assert(std::fabs(EffectiveAccessTimeNs(0.00) - 401.0) < 1e-6);
  assert(IsCanonical48(0x0000'7FFF'FFFF'FFFFULL));
  assert(!IsCanonical48(0x0000'8000'0000'0000ULL));
  assert(!IsCanonical48(0xFFFF'7FFF'FFFF'FFFFULL));
  assert(IsCanonical48(0xFFFF'8000'0000'0000ULL));
  std::cout << "[19.2] Verified TLB EAT (87.4 ns / 401.0 ns) & canonical checks\n";

  // 19.4 & 19.5: 4-level bit split, 2 MiB huge page entry, hole size
  const LinearAddress4Level sample{0xFFFF'8000'FFFF'0123ULL};
  assert(sample.Part(4) == 256);
  assert(sample.Part(3) == 3);
  assert(sample.Part(2) == 511);
  assert(sample.Part(1) == 496);
  assert(sample.Part(0) == 0x123);

  PageMapEntry huge{};
  huge.bits.present = 1;
  huge.bits.writable = 1;
  huge.bits.huge_page = 1;
  huge.SetPhysAddr(0x0020'0000ULL);
  assert(huge.data == 0x0020'0083ULL);
  static_assert((~0ULL - ((1ULL << 48) - 1ULL)) == kNonCanonicalHoleBytes);
  std::cout << "[19.4/19.5] Verified 4-level split (256,3,511,496,0x123) & 0x200083\n";

  // 19.6: Non-aligned p_vaddr & 2 MiB gap savings
  assert(NumPagesDay19a(4096) == 1);
  assert(NumPagesExact(kAppImageBase + 0x800ULL, 4096) == 2);
  const uint64_t bulk_pages = NumPagesExact(kAppImageBase, 0x0020'1000ULL);
  const uint64_t per_seg_pages =
      NumPagesExact(kAppImageBase, 8192ULL) + NumPagesExact(kAppImageBase + 0x0020'0000ULL, 4096ULL);
  assert(bulk_pages == 513 && per_seg_pages == 3 && (bulk_pages - per_seg_pages) == 510);
  std::cout << "[19.6] Verified unaligned (1 vs 2) & 2MiB gap (513 -> 3, saved 510)\n";

  // 19.7 & 19.8: SetupPageMaps / CleanPageMaps across 6 workloads + Column 19.2 structured bindings
  struct Workload {
    const char* name;
    uint64_t vaddr;
    size_t pages;
    size_t expected_frames;
  };
  const std::vector<Workload> workloads{
      {"apps/rpn", kAppImageBase, 2, 5},
      {"apps/large (3 MiB)", kAppImageBase, 768, 772},
      {"16 MiB", kAppImageBase, 4096, 4106},
      {"cross-PD (2 MiB)", kAppImageBase + 0x001F'E000ULL, 4, 8},
      {"cross-PDPT (1 GiB)", kAppImageBase + 0x3FFF'F000ULL, 3, 8},
  };

  for (const auto& wl : workloads) {
    FrameArena arena;
    auto [pml4_pa, err] = arena.AllocTable();
    assert(err == ErrorCode::kSuccess);
    const auto s1 = SetupPageMaps(arena, pml4_pa, wl.vaddr, wl.pages);
    assert(s1.error == ErrorCode::kSuccess);
    assert(s1.allocated_frames == wl.expected_frames);

    // Idempotent second call allocates 0 frames
    const auto s2 = SetupPageMaps(arena, pml4_pa, wl.vaddr, wl.pages);
    assert(s2.error == ErrorCode::kSuccess);
    assert(s2.allocated_frames == 0);
    assert(s2.reused_entries > 0);

    // Post-order CleanPageMaps frees all app frames and clears TLB
    const size_t freed = CleanPageMaps(arena, pml4_pa, wl.vaddr);
    assert(freed == wl.expected_frames);
    assert(arena.active_frames == 1);  // Only root PML4 remains
    assert(arena.tlb.empty());

    // Idempotent second clean frees 0 frames
    assert(CleanPageMaps(arena, pml4_pa, wl.vaddr) == 0);
    arena.FreeFrame(pml4_pa);
    assert(arena.active_frames == 0);
    std::cout << "[19.7/19.8] " << wl.name << ": alloc=" << s1.allocated_frames
              << ", reuse=" << s2.allocated_frames << ", freed=" << freed << ", active_after=0\n";
  }

  // Multi-segment 2 MiB gap E2E (7 frames total: 2+1 data + 2 PT + 1 PD + 1 PDPT)
  {
    FrameArena arena;
    auto [pml4_pa, err] = arena.AllocTable();
    assert(err == ErrorCode::kSuccess);
    const auto a = SetupPageMaps(arena, pml4_pa, kAppImageBase, 2);
    const auto b = SetupPageMaps(arena, pml4_pa, kAppImageBase + 0x0020'0000ULL, 1);
    assert(a.allocated_frames == 5 && b.allocated_frames == 2);
    const size_t freed = CleanPageMaps(arena, pml4_pa, kAppImageBase);
    assert(freed == 7 && arena.active_frames == 1 && arena.tlb.empty());
    arena.FreeFrame(pml4_pa);
    assert(arena.active_frames == 0);
  }

  // Audit C5: NX bit 63 division trap vs 40-bit mask
  PageMapEntry nx{};
  nx.SetPhysAddr(0x0010'0000ULL);
  nx.bits.no_execute = 1;
  assert((nx.data / kPageSize4K) == 2251799813685504ULL);
  assert(nx.bits.addr == 256ULL);
  std::cout << "[19.8] Verified NX div trap (2251799813685504 vs safe 256)\n";

  std::cout << "All Chapter 19 exercises verified successfully!\n";
  return 0;
}
