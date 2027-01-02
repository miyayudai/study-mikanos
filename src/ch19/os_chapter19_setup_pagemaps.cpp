#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ch19_setup_pagemaps {

constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kPageMask4K = kPageSize4K - 1ULL;
constexpr size_t kEntriesPerTable = 512;
constexpr uint64_t kAppImageBase = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kPml4LastPage = 0xFFFF'FFFF'FFFF'F000ULL;
constexpr uint64_t kSimPhysBase = 0x0000'0000'0010'0000ULL;  // 1 MiB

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

  constexpr int Part(int page_map_level) const noexcept {
    switch (page_map_level) {
      case 0: return static_cast<int>(parts.offset);
      case 1: return static_cast<int>(parts.page);
      case 2: return static_cast<int>(parts.dir);
      case 3: return static_cast<int>(parts.pdp);
      case 4: return static_cast<int>(parts.pml4);
      default: return 0;
    }
  }

  constexpr void SetPart(int page_map_level, int v) noexcept {
    const auto uv = static_cast<uint64_t>(v) & 0x1FFULL;
    switch (page_map_level) {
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
    uint64_t high_bits : 12;
  } __attribute__((packed)) bits;

  constexpr uint64_t PhysAddr() const noexcept {
    return bits.addr << 12;
  }

  constexpr void SetPhysAddr(uint64_t p) noexcept {
    bits.addr = p >> 12;
  }
};

static_assert(sizeof(LinearAddress4Level) == 8);
static_assert(sizeof(PageMapEntry) == 8);
static_assert(kPageSize4K == 4096ULL);
static_assert(kEntriesPerTable * sizeof(PageMapEntry) == kPageSize4K);

enum class ErrorCode {
  kSuccess = 0,
  kNoEnoughMemory,
  kAddressSpaceOverflow,
  kUnalignedCR3,
};

const char* ErrorName(ErrorCode err) {
  switch (err) {
    case ErrorCode::kSuccess: return "kSuccess";
    case ErrorCode::kNoEnoughMemory: return "kNoEnoughMemory";
    case ErrorCode::kAddressSpaceOverflow: return "kAddressSpaceOverflow";
    case ErrorCode::kUnalignedCR3: return "kUnalignedCR3";
  }
  return "kUnknown";
}

// Simulated 4 KiB-frame physical memory pool (avoids truncating host ASLR pointers into 40-bit bits.addr)
struct FrameArena {
  size_t max_frames = 0;
  std::vector<std::array<PageMapEntry, kEntriesPerTable>> storage;
  std::vector<bool> used;
  size_t active_frames = 0;
  size_t pml4_frame_id = 0;

  explicit FrameArena(size_t capacity) : max_frames(capacity), storage(capacity), used(capacity, false) {
    for (auto& frame : storage) {
      frame.fill(PageMapEntry{0});
    }
    auto pml4 = Allocate();
    assert(pml4.has_value());
    pml4_frame_id = *pml4;
  }

  std::optional<size_t> Allocate() {
    for (size_t i = 0; i < max_frames; ++i) {
      if (!used[i]) {
        used[i] = true;
        storage[i].fill(PageMapEntry{0});  // Matches NewPageMap(): memset(e, 0, sizeof(uint64_t)*512)
        ++active_frames;
        return i;
      }
    }
    return std::nullopt;
  }

  void Free(size_t frame_id) {
    assert(frame_id < max_frames && used[frame_id]);
    used[frame_id] = false;
    --active_frames;
  }

  uint64_t FramePhysAddr(size_t frame_id) const {
    return kSimPhysBase + static_cast<uint64_t>(frame_id) * kPageSize4K;
  }

  size_t PhysToFrameId(uint64_t phys_addr) const {
    assert(phys_addr >= kSimPhysBase);
    const uint64_t off = phys_addr - kSimPhysBase;
    assert((off & kPageMask4K) == 0);
    const size_t id = static_cast<size_t>(off / kPageSize4K);
    assert(id < max_frames);
    return id;
  }

  PageMapEntry* TableAt(uint64_t phys_addr) {
    return storage[PhysToFrameId(phys_addr)].data();
  }

  const PageMapEntry* TableAt(uint64_t phys_addr) const {
    return storage[PhysToFrameId(phys_addr)].data();
  }

  uint64_t Pml4Phys() const {
    return FramePhysAddr(pml4_frame_id);
  }

  // Non-PML4 frames allocated for app page tables & data pages
  size_t AppAllocatedFrames() const {
    return active_frames - 1;
  }

  std::optional<uint64_t> Translate(uint64_t vaddr) const {
    LinearAddress4Level la{vaddr};
    uint64_t table_phys = Pml4Phys();
    for (int level = 4; level >= 1; --level) {
      const auto* table = TableAt(table_phys);
      const PageMapEntry entry = table[la.Part(level)];
      if (!entry.bits.present) {
        return std::nullopt;
      }
      if (level == 1) {
        return entry.PhysAddr() + la.parts.offset;
      }
      table_phys = entry.PhysAddr();
    }
    return std::nullopt;
  }
};

struct SetupResult {
  size_t remain_pages = 0;
  ErrorCode error = ErrorCode::kSuccess;
  std::vector<size_t> new_frames;
  size_t writable_overwrites = 0;
};

struct SetupOptions {
  bool reset_lower_parts = true;       // False reproduces Audit S3
  bool check_pml4_overflow = false;    // True fixes Audit S2
  bool rollback_on_error = false;      // True fixes Audit S4
  bool mask_cr3_low12 = false;         // True fixes Audit S5
  bool preserve_existing_rw = false;   // True avoids Audit S6 overwrite
};

void ResetLowerParts(LinearAddress4Level& addr, int page_map_level) {
  for (int level = page_map_level - 1; level >= 1; --level) {
    addr.SetPart(level, 0);
  }
}

SetupResult SetNewPageMapIfNotPresent(FrameArena& arena, PageMapEntry& entry) {
  if (entry.bits.present) {
    return {0, ErrorCode::kSuccess, {}, 0};
  }
  auto frame = arena.Allocate();
  if (!frame.has_value()) {
    return {0, ErrorCode::kNoEnoughMemory, {}, 0};
  }
  entry.SetPhysAddr(arena.FramePhysAddr(*frame));
  entry.bits.present = 1;
  return {0, ErrorCode::kSuccess, {*frame}, 0};
}

SetupResult SetupPageMapRecursive(
    FrameArena& arena,
    uint64_t page_map_phys,
    int page_map_level,
    LinearAddress4Level addr,
    size_t num_4kpages,
    const SetupOptions& opts,
    std::vector<size_t>& allocated_log,
    std::vector<std::pair<uint64_t, PageMapEntry>>& entry_backup) {
  size_t writable_overwrites = 0;

  while (num_4kpages > 0) {
    const int entry_index = addr.Part(page_map_level);
    auto* page_map = arena.TableAt(page_map_phys);
    PageMapEntry& entry = page_map[entry_index];

    const bool was_present = (entry.bits.present != 0);
    const bool was_readonly = (was_present && entry.bits.writable == 0);
    const PageMapEntry prev_entry = entry;

    auto alloc_res = SetNewPageMapIfNotPresent(arena, entry);
    if (alloc_res.error != ErrorCode::kSuccess) {
      return {num_4kpages, alloc_res.error, {}, writable_overwrites};
    }
    if (!alloc_res.new_frames.empty()) {
      allocated_log.push_back(alloc_res.new_frames[0]);
      if (opts.rollback_on_error) {
        entry_backup.push_back({page_map_phys + static_cast<uint64_t>(entry_index) * sizeof(PageMapEntry), prev_entry});
      }
    }

    if (was_readonly) {
      ++writable_overwrites;
      if (!opts.preserve_existing_rw) {
        entry.bits.writable = 1;
      }
    } else if (!was_present) {
      entry.bits.writable = 1;
    }

    if (page_map_level == 1) {
      --num_4kpages;
    } else {
      const uint64_t child_phys = entry.PhysAddr();
      auto sub = SetupPageMapRecursive(
          arena, child_phys, page_map_level - 1, addr, num_4kpages, opts, allocated_log, entry_backup);
      writable_overwrites += sub.writable_overwrites;
      if (sub.error != ErrorCode::kSuccess) {
        // Matches day19a: outer returns pre-recursion num_4kpages
        return {num_4kpages, sub.error, {}, writable_overwrites};
      }
      num_4kpages = sub.remain_pages;
    }

    if (entry_index == 511) {
      break;
    }

    addr.SetPart(page_map_level, entry_index + 1);
    if (opts.reset_lower_parts) {
      ResetLowerParts(addr, page_map_level);
    }
  }

  return {num_4kpages, ErrorCode::kSuccess, {}, writable_overwrites};
}

SetupResult SetupPageMaps(
    FrameArena& arena,
    uint64_t cr3_value,
    LinearAddress4Level addr,
    size_t num_4kpages,
    const SetupOptions& opts = {}) {
  uint64_t pml4_phys = cr3_value;
  if (opts.mask_cr3_low12) {
    pml4_phys &= ~kPageMask4K;
  } else if ((cr3_value & kPageMask4K) != 0) {
    return {num_4kpages, ErrorCode::kUnalignedCR3, {}, 0};
  }

  std::vector<size_t> allocated_log;
  std::vector<std::pair<uint64_t, PageMapEntry>> entry_backup;
  auto res = SetupPageMapRecursive(arena, pml4_phys, 4, addr, num_4kpages, opts, allocated_log, entry_backup);

  if (res.error == ErrorCode::kSuccess && opts.check_pml4_overflow && res.remain_pages > 0) {
    res.error = ErrorCode::kAddressSpaceOverflow;
  }

  if (res.error != ErrorCode::kSuccess && opts.rollback_on_error) {
    // Restore modified table entries and free newly allocated frames
    for (auto it = entry_backup.rbegin(); it != entry_backup.rend(); ++it) {
      const uint64_t slot_phys = it->first;
      const uint64_t table_phys = slot_phys & ~kPageMask4K;
      const size_t idx = static_cast<size_t>((slot_phys & kPageMask4K) / sizeof(PageMapEntry));
      arena.TableAt(table_phys)[idx] = it->second;
    }
    for (size_t fid : allocated_log) {
      arena.Free(fid);
    }
    allocated_log.clear();
  }

  res.new_frames = std::move(allocated_log);
  return res;
}

// Closed-form frame count for an initially empty PML4 slot starting at addr spanning num_4kpages
struct FrameBreakdown {
  size_t data_pages;
  size_t pt_tables;
  size_t pd_tables;
  size_t pdpt_tables;
  size_t total() const { return data_pages + pt_tables + pd_tables + pdpt_tables; }
};

FrameBreakdown ComputeNewFramesClosedForm(uint64_t start_vaddr, size_t num_4kpages) {
  if (num_4kpages == 0) {
    return {0, 0, 0, 0};
  }
  const uint64_t first_pt_idx = start_vaddr >> 12;
  const uint64_t last_pt_idx = first_pt_idx + (num_4kpages - 1ULL);

  const uint64_t pt_count = (last_pt_idx >> 9) - (first_pt_idx >> 9) + 1ULL;
  const uint64_t pd_count = (last_pt_idx >> 18) - (first_pt_idx >> 18) + 1ULL;
  const uint64_t pdpt_count = (last_pt_idx >> 27) - (first_pt_idx >> 27) + 1ULL;
  return {
      num_4kpages,
      static_cast<size_t>(pt_count),
      static_cast<size_t>(pd_count),
      static_cast<size_t>(pdpt_count),
  };
}

void VerifyLinearAddressAndEntry() {
  LinearAddress4Level la{kAppImageBase + 0x001F'E123ULL};
  assert(la.Part(4) == 256);
  assert(la.Part(3) == 0);
  assert(la.Part(2) == 0);
  assert(la.Part(1) == 510);
  assert(la.Part(0) == 0x123);

  la.SetPart(2, 1);
  la.SetPart(1, 0);
  assert(la.Part(2) == 1 && la.Part(1) == 0 && la.Part(0) == 0x123);

  PageMapEntry e{0};
  e.SetPhysAddr(0x0000'0000'1234'5000ULL);
  e.bits.present = 1;
  e.bits.writable = 1;
  assert(e.PhysAddr() == 0x0000'0000'1234'5000ULL);
  assert((e.data & 0xFFFULL) == 0x003ULL);
}

void VerifyFrameCountsAndBoundaries() {
  struct Case {
    const char* name;
    uint64_t vaddr;
    size_t pages;
    size_t expected_total;
  };
  const std::array<Case, 5> cases = {{
      {"rpn (2 pages)", kAppImageBase, 2, 5},
      {"apps/large (3 MiB, 768 pages)", kAppImageBase, 768, 772},
      {"16 MiB app (4096 pages)", kAppImageBase, 4096, 4106},
      {"Cross-PD boundary (PD[0]/PT[510..511] -> PD[1]/PT[0..1])", kAppImageBase + 0x001F'E000ULL, 4, 8},
      {"Cross-PDPT 1 GiB boundary", kAppImageBase + 0x3FFF'F000ULL, 3, 8},
  }};

  for (const auto& c : cases) {
    FrameArena arena(c.expected_total + 16);
    auto res = SetupPageMaps(arena, arena.Pml4Phys(), LinearAddress4Level{c.vaddr}, c.pages);
    assert(res.error == ErrorCode::kSuccess);
    assert(res.remain_pages == 0);
    assert(arena.AppAllocatedFrames() == c.expected_total);

    const auto cf = ComputeNewFramesClosedForm(c.vaddr, c.pages);
    assert(cf.total() == c.expected_total);

    // Every requested page must be mapped and distinct
    for (size_t i = 0; i < c.pages; ++i) {
      auto pa = arena.Translate(c.vaddr + i * kPageSize4K);
      assert(pa.has_value());
      assert((*pa & kPageMask4K) == 0);
    }

    // Re-running on same range must be idempotent (0 new frames)
    auto again = SetupPageMaps(arena, arena.Pml4Phys(), LinearAddress4Level{c.vaddr}, c.pages);
    assert(again.error == ErrorCode::kSuccess);
    assert(again.new_frames.empty());
    assert(arena.AppAllocatedFrames() == c.expected_total);

    std::cout << "[OK] " << c.name << ": data=" << cf.data_pages
              << ", PT=" << cf.pt_tables << ", PD=" << cf.pd_tables
              << ", PDPT=" << cf.pdpt_tables << ", total=" << arena.AppAllocatedFrames() << " frames\n";
  }
}

void VerifyAuditPitfalls() {
  // S2: PML4[511] wrap-around drops remaining page in day19a
  {
    FrameArena a1(16);
    auto r1 = SetupPageMaps(a1, a1.Pml4Phys(), LinearAddress4Level{kPml4LastPage}, 2, SetupOptions{});
    assert(r1.error == ErrorCode::kSuccess);
    assert(r1.remain_pages == 1);  // silently dropped!
    assert(a1.Translate(kPml4LastPage).has_value());

    FrameArena a2(16);
    SetupOptions strict;
    strict.check_pml4_overflow = true;
    strict.rollback_on_error = true;
    auto r2 = SetupPageMaps(a2, a2.Pml4Phys(), LinearAddress4Level{kPml4LastPage}, 2, strict);
    assert(r2.error == ErrorCode::kAddressSpaceOverflow);
    assert(a2.AppAllocatedFrames() == 0);
    std::cout << "[OK] Audit S2 (PML4[511] wrap): day19a=kSuccess(remain=" << r1.remain_pages
              << ") vs strict=" << ErrorName(r2.error) << "(leaked=" << a2.AppAllocatedFrames() << ")\n";
  }

  // S3: Missing SetPart(level, 0) causes staircase gap across PD boundary
  {
    const uint64_t start = kAppImageBase + 0x001F'E000ULL;  // PD[0], PT[510]
    FrameArena arena(32);
    SetupOptions buggy;
    buggy.reset_lower_parts = false;
    auto r = SetupPageMaps(arena, arena.Pml4Phys(), LinearAddress4Level{start}, 4, buggy);
    assert(r.error == ErrorCode::kSuccess);
    assert(arena.Translate(start + 0 * kPageSize4K).has_value());
    assert(arena.Translate(start + 1 * kPageSize4K).has_value());
    assert(!arena.Translate(start + 2 * kPageSize4K).has_value());  // PD[1], PT[0] MISSING!
    assert(arena.Translate(kAppImageBase + 0x0020'0000ULL + 510 * kPageSize4K).has_value());  // jumped to PT[510]!
    std::cout << "[OK] Audit S3 (missing SetPart=0): PD[1]/PT[0] unmapped, jumped +510 pages (2088960 B gap)\n";
  }

  // S4: OOM mid-way leaks frames in day19a vs rolls back cleanly in strict
  {
    // Need 5 app frames + 1 PML4 = 6 total; give capacity 5 (1 PML4 + 4 app frames -> fails on 2nd data page)
    FrameArena a1(5);
    auto r1 = SetupPageMaps(a1, a1.Pml4Phys(), LinearAddress4Level{kAppImageBase}, 2, SetupOptions{});
    assert(r1.error == ErrorCode::kNoEnoughMemory);
    assert(a1.AppAllocatedFrames() == 4);  // leaked!

    FrameArena a2(5);
    SetupOptions strict;
    strict.rollback_on_error = true;
    auto r2 = SetupPageMaps(a2, a2.Pml4Phys(), LinearAddress4Level{kAppImageBase}, 2, strict);
    assert(r2.error == ErrorCode::kNoEnoughMemory);
    assert(a2.AppAllocatedFrames() == 0);
    assert(!a2.Translate(kAppImageBase).has_value());
    std::cout << "[OK] Audit S4 (OOM rollback): day19a leaked=" << a1.AppAllocatedFrames()
              << " frames vs strict leaked=" << a2.AppAllocatedFrames() << " frames\n";
  }

  // S5: CR3 low-12-bit PCID/PWT/PCD flags
  {
    FrameArena arena(16);
    const uint64_t cr3_with_pcid = arena.Pml4Phys() | 0x005ULL;
    auto r1 = SetupPageMaps(arena, cr3_with_pcid, LinearAddress4Level{kAppImageBase}, 1, SetupOptions{});
    assert(r1.error == ErrorCode::kUnalignedCR3);

    SetupOptions strict;
    strict.mask_cr3_low12 = true;
    auto r2 = SetupPageMaps(arena, cr3_with_pcid, LinearAddress4Level{kAppImageBase}, 1, strict);
    assert(r2.error == ErrorCode::kSuccess);
    assert(arena.AppAllocatedFrames() == 4);
    std::cout << "[OK] Audit S5 (CR3 low 12b): unmasked=" << ErrorName(r1.error)
              << " vs masked=" << ErrorName(r2.error) << "\n";
  }

  // S6: Overwriting writable=1 on pre-existing read-only entry
  {
    FrameArena arena(16);
    auto r0 = SetupPageMaps(arena, arena.Pml4Phys(), LinearAddress4Level{kAppImageBase}, 1, SetupOptions{});
    assert(r0.error == ErrorCode::kSuccess);
    // Simulate read-only PT entry
    LinearAddress4Level la{kAppImageBase};
    uint64_t table_phys = arena.Pml4Phys();
    for (int level = 4; level >= 2; --level) {
      table_phys = arena.TableAt(table_phys)[la.Part(level)].PhysAddr();
    }
    PageMapEntry& leaf = arena.TableAt(table_phys)[la.Part(1)];
    leaf.bits.writable = 0;

    auto r_day19a = SetupPageMaps(arena, arena.Pml4Phys(), LinearAddress4Level{kAppImageBase}, 1, SetupOptions{});
    assert(r_day19a.writable_overwrites == 1 && leaf.bits.writable == 1);

    leaf.bits.writable = 0;
    SetupOptions strict;
    strict.preserve_existing_rw = true;
    auto r_strict = SetupPageMaps(arena, arena.Pml4Phys(), LinearAddress4Level{kAppImageBase}, 1, strict);
    assert(r_strict.writable_overwrites == 1 && leaf.bits.writable == 0);
    std::cout << "[OK] Audit S6 (R/W overwrite): day19a forced RW=1 vs strict preserved RW=0\n";
  }
}

}  // namespace ch19_setup_pagemaps

int main() {
  using namespace ch19_setup_pagemaps;
  std::cout << "=== Chapter 19.7 SetupPageMaps C++20 Verification ===\n";
  VerifyLinearAddressAndEntry();
  VerifyFrameCountsAndBoundaries();
  VerifyAuditPitfalls();
  std::cout << "All Chapter 19.7 SetupPageMaps checks passed!\n";
  return 0;
}
