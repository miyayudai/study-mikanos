#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ch19_clean_pagemaps {

constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kPageMask4K = kPageSize4K - 1ULL;
constexpr size_t kEntriesPerTable = 512;
constexpr uint64_t kAppImageBase = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kSimPhysBase = 0x0000'0000'0010'0000ULL;  // 1 MiB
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
    uint64_t avl_high : 11;
    uint64_t no_execute : 1;
  } __attribute__((packed)) bits;

  constexpr uint64_t PhysAddr() const noexcept {
    return bits.addr << 12;
  }

  constexpr void SetPhysAddr(uint64_t p) noexcept {
    bits.addr = p >> 12;
  }
};

enum class ErrorCode {
  kSuccess = 0,
  kNoEnoughMemory,
  kUnalignedCR3,
  kDoubleFree,
  kNullPdpDeref,
  kSimulatedFreeFailure,
  kHugePageUnexpected,
};

const char* ErrorName(ErrorCode err) {
  switch (err) {
    case ErrorCode::kSuccess: return "kSuccess";
    case ErrorCode::kNoEnoughMemory: return "kNoEnoughMemory";
    case ErrorCode::kUnalignedCR3: return "kUnalignedCR3";
    case ErrorCode::kDoubleFree: return "kDoubleFree";
    case ErrorCode::kNullPdpDeref: return "kNullPdpDeref";
    case ErrorCode::kSimulatedFreeFailure: return "kSimulatedFreeFailure";
    case ErrorCode::kHugePageUnexpected: return "kHugePageUnexpected";
  }
  return "kUnknown";
}

// Mirrors MikanOS kernel/error.hpp WithError<T> aggregate (Column 19.2)
template <class T>
struct WithError {
  T value;
  ErrorCode error;
};

static_assert(sizeof(LinearAddress4Level) == 8);
static_assert(sizeof(PageMapEntry) == 8);
static_assert(kEntriesPerTable * sizeof(PageMapEntry) == kPageSize4K);
static_assert(std::is_aggregate_v<WithError<size_t>>);
static_assert(std::is_standard_layout_v<WithError<size_t>>);

struct CleanEvent {
  int level = 0;        // 1=Data(PT entry), 2=PT(PD entry), 3=PD(PDPT entry), 4=PDPT(PML4 entry)
  int index = 0;
  size_t frame_id = 0;
};

struct FrameArena {
  size_t max_frames = 0;
  std::vector<std::array<PageMapEntry, kEntriesPerTable>> storage;
  std::vector<bool> used;
  std::vector<int> frame_level;  // 0=PML4/unassigned, 1=data, 2=PT, 3=PD, 4=PDPT
  std::vector<CleanEvent> free_events;
  std::unordered_map<uint64_t, size_t> tlb;  // vaddr -> frame_id
  size_t active_frames = 0;
  size_t pml4_frame_id = 0;
  size_t double_free_count = 0;
  size_t uaf_reads = 0;
  size_t huge_page_misrec_count = 0;
  int fail_free_after = -1;  // if >= 0, fail Free() on the N-th call (0-indexed)
  int free_call_count = 0;

  explicit FrameArena(size_t capacity)
      : max_frames(capacity),
        storage(capacity),
        used(capacity, false),
        frame_level(capacity, 0) {
    for (auto& f : storage) {
      f.fill(PageMapEntry{0});
    }
    auto [id, err] = Allocate(0);
    assert(err == ErrorCode::kSuccess);
    pml4_frame_id = id;
  }

  uint64_t PhysAddrOf(size_t frame_id) const noexcept {
    return kSimPhysBase + static_cast<uint64_t>(frame_id) * kPageSize4K;
  }

  size_t FrameIdFromPhys(uint64_t phys) const noexcept {
    if (phys < kSimPhysBase) return kInvalidFrame;
    const uint64_t diff = phys - kSimPhysBase;
    if ((diff & kPageMask4K) != 0) return kInvalidFrame;
    const size_t id = static_cast<size_t>(diff / kPageSize4K);
    return (id < max_frames) ? id : kInvalidFrame;
  }

  WithError<size_t> Allocate(int level) {
    for (size_t i = 0; i < max_frames; ++i) {
      if (!used[i]) {
        used[i] = true;
        frame_level[i] = level;
        storage[i].fill(PageMapEntry{0});
        ++active_frames;
        return {i, ErrorCode::kSuccess};
      }
    }
    return {kInvalidFrame, ErrorCode::kNoEnoughMemory};
  }

  ErrorCode Free(size_t frame_id, int level, int index) {
    if (fail_free_after >= 0 && free_call_count == fail_free_after) {
      ++free_call_count;
      return ErrorCode::kSimulatedFreeFailure;
    }
    ++free_call_count;
    if (frame_id >= max_frames || !used[frame_id]) {
      ++double_free_count;
      return ErrorCode::kDoubleFree;
    }
    used[frame_id] = false;
    storage[frame_id].fill(PageMapEntry{0});
    --active_frames;
    free_events.push_back(CleanEvent{level, index, frame_id});
    return ErrorCode::kSuccess;
  }

  void FlushTLB() { tlb.clear(); }

  size_t AppFramesActive() const noexcept {
    return active_frames > 0 ? active_frames - 1 : 0;  // exclude PML4
  }
};

WithError<size_t> SetNewPageMapIfNotPresent(FrameArena& arena, PageMapEntry& entry, int child_level) {
  if (entry.bits.present) {
    const size_t fid = arena.FrameIdFromPhys(entry.PhysAddr());
    assert(fid != kInvalidFrame);
    return {fid, ErrorCode::kSuccess};
  }
  auto [child_id, err] = arena.Allocate(child_level);
  if (err != ErrorCode::kSuccess) {
    return {kInvalidFrame, err};
  }
  entry.SetPhysAddr(arena.PhysAddrOf(child_id));
  entry.bits.present = 1;
  return {child_id, ErrorCode::kSuccess};
}

WithError<size_t> SetupPageMap(
    FrameArena& arena,
    size_t table_id,
    int page_map_level,
    LinearAddress4Level addr,
    size_t num_4kpages) {
  while (num_4kpages > 0) {
    const int entry_index = addr.Part(page_map_level);
    auto [child_id, err] = SetNewPageMapIfNotPresent(
        arena, arena.storage[table_id][static_cast<size_t>(entry_index)], page_map_level);
    if (err != ErrorCode::kSuccess) {
      return {num_4kpages, err};
    }
    arena.storage[table_id][static_cast<size_t>(entry_index)].bits.writable = 1;

    if (page_map_level == 1) {
      arena.tlb[addr.value & ~kPageMask4K] = child_id;
      --num_4kpages;
    } else {
      auto [num_remain_pages, child_err] =
          SetupPageMap(arena, child_id, page_map_level - 1, addr, num_4kpages);
      if (child_err != ErrorCode::kSuccess) {
        return {num_remain_pages, child_err};
      }
      num_4kpages = num_remain_pages;
    }

    if (entry_index == 511) {
      break;
    }
    addr.SetPart(page_map_level, entry_index + 1);
    for (int lv = page_map_level - 1; lv >= 1; --lv) {
      addr.SetPart(lv, 0);
    }
  }
  return {num_4kpages, ErrorCode::kSuccess};
}

ErrorCode SetupPageMaps(FrameArena& arena, LinearAddress4Level addr, size_t num_4kpages) {
  return SetupPageMap(arena, arena.pml4_frame_id, 4, addr, num_4kpages).error;
}

struct CleanOptions {
  bool check_pml4_present = true;
  bool clear_entry_data = true;
  bool flush_tlb = true;
  bool post_order = true;
  bool handle_huge_page = true;
  bool mask_cr3_low12 = true;
  bool defer_pml4_clear = false;
  uint64_t cr3_flags = 0;
};

ErrorCode CleanPageMap(
    FrameArena& arena,
    size_t table_id,
    int page_map_level,
    const CleanOptions& opts) {
  for (int i = 0; i < static_cast<int>(kEntriesPerTable); ++i) {
    PageMapEntry entry = arena.storage[table_id][static_cast<size_t>(i)];
    if (!entry.bits.present) {
      continue;
    }

    const size_t child_id = arena.FrameIdFromPhys(entry.PhysAddr());
    if (child_id == kInvalidFrame) {
      return ErrorCode::kNullPdpDeref;
    }

    const bool is_huge = (page_map_level > 1) && (entry.bits.huge_page == 1);
    if (is_huge && !opts.handle_huge_page) {
      ++arena.huge_page_misrec_count;
      return ErrorCode::kHugePageUnexpected;
    }

    if (!opts.post_order) {
      // Fault C3: Free child table BEFORE recursing into its entries (Use-After-Free)
      if (auto err = arena.Free(child_id, page_map_level, i); err != ErrorCode::kSuccess) {
        return err;
      }
      if (page_map_level > 1 && !is_huge) {
        ++arena.uaf_reads;  // Reading already-freed child frame!
      }
      if (opts.clear_entry_data) {
        arena.storage[table_id][static_cast<size_t>(i)].data = 0;
      }
      continue;
    }

    if (page_map_level > 1 && !is_huge) {
      if (auto err = CleanPageMap(arena, child_id, page_map_level - 1, opts);
          err != ErrorCode::kSuccess) {
        return err;
      }
    }

    if (auto err = arena.Free(child_id, page_map_level, i); err != ErrorCode::kSuccess) {
      return err;
    }
    if (opts.clear_entry_data) {
      arena.storage[table_id][static_cast<size_t>(i)].data = 0;
    }
  }
  return ErrorCode::kSuccess;
}

ErrorCode CleanPageMaps(
    FrameArena& arena,
    LinearAddress4Level addr,
    const CleanOptions& opts) {
  const uint64_t raw_cr3 = arena.PhysAddrOf(arena.pml4_frame_id) | (opts.cr3_flags & kPageMask4K);
  if (!opts.mask_cr3_low12 && (raw_cr3 & kPageMask4K) != 0) {
    return ErrorCode::kUnalignedCR3;
  }
  const uint64_t pml4_phys = raw_cr3 & ~kPageMask4K;
  const size_t pml4_id = arena.FrameIdFromPhys(pml4_phys);
  if (pml4_id == kInvalidFrame) {
    return ErrorCode::kNullPdpDeref;
  }

  PageMapEntry& pml4_entry = arena.storage[pml4_id][static_cast<size_t>(addr.parts.pml4)];
  if (!pml4_entry.bits.present) {
    if (opts.check_pml4_present) {
      return ErrorCode::kSuccess;
    }
    // day19a (89b6e0c): omitted present check -> dereferences nullptr!
    return ErrorCode::kNullPdpDeref;
  }

  const size_t pdp_id = arena.FrameIdFromPhys(pml4_entry.PhysAddr());
  if (!opts.defer_pml4_clear) {
    pml4_entry.data = 0;
  }

  if (auto err = CleanPageMap(arena, pdp_id, 3, opts); err != ErrorCode::kSuccess) {
    return err;
  }

  if (auto err = arena.Free(pdp_id, 4, static_cast<int>(addr.parts.pml4));
      err != ErrorCode::kSuccess) {
    return err;
  }

  if (opts.defer_pml4_clear) {
    pml4_entry.data = 0;
  }

  if (opts.flush_tlb) {
    arena.FlushTLB();
  }
  return ErrorCode::kSuccess;
}

void VerifyColumn19_2StructuredBindings() {
  // 1) C array binding
  int arr[2] = {19, 8};
  auto [sec_major, sec_minor] = arr;
  assert(sec_major == 19 && sec_minor == 8);

  // 2) Tuple-like bindings (pair, tuple, array)
  std::pair<std::string, int> p{"CleanPageMaps", 4};
  auto [fn_name, levels] = p;
  assert(fn_name == "CleanPageMaps" && levels == 4);

  std::tuple<int, int, int> tup{256, 0, 0};
  const auto& [pml4_i, pdp_i, pd_i] = tup;
  assert(pml4_i == 256 && pdp_i == 0 && pd_i == 0);

  std::array<uint64_t, 2> bounds{kAppImageBase, kPageSize4K};
  auto [base, pgsz] = bounds;
  assert(base == kAppImageBase && pgsz == kPageSize4K);

  // 3) Aggregate struct WithError<T>: copy vs reference vs const reference
  WithError<size_t> we{772, ErrorCode::kSuccess};
  auto [copied_val, copied_err] = we;
  copied_val = 999;
  assert(we.value == 772 && copied_err == ErrorCode::kSuccess);  // copy did NOT mutate we

  auto& [ref_val, ref_err] = we;
  ref_val = 5;
  ref_err = ErrorCode::kNoEnoughMemory;
  assert(we.value == 5 && we.error == ErrorCode::kNoEnoughMemory);  // ref DID mutate we

  // 4) C++20 allows capturing structured bindings in lambdas (forbidden in C++17)
  const int captured = [copied_val]() { return static_cast<int>(copied_val); }();
  assert(captured == 999);

  // 5) Shadowing demonstration matching osbook_day19a terminal.cpp lines 103 & 112
  WithError<int> outer{10, ErrorCode::kSuccess};
  auto [child_map, outer_err] = outer;
  assert(child_map == 10 && outer_err == ErrorCode::kSuccess);
  {
    WithError<int> inner{0, ErrorCode::kNoEnoughMemory};
    auto [remain_pages, inner_err] = inner;
    assert(remain_pages == 0 && inner_err == ErrorCode::kNoEnoughMemory);
  }
  assert(outer_err == ErrorCode::kSuccess);

  std::cout << "[Column 19.2] Structured bindings verified: array, tuple/pair/array, "
            << "WithError<T> aggregate copy vs ref, C++20 lambda capture.\n";
}

void VerifyWorkloadsAndPostOrder() {
  struct Workload {
    const char* name;
    uint64_t vaddr;
    size_t pages;
    size_t expected_app_frames;
  };
  const Workload workloads[] = {
      {"apps/rpn", kAppImageBase, 2, 5},
      {"apps/large", kAppImageBase, 768, 772},
      {"16MiB", kAppImageBase, 4096, 4106},
      {"cross-PD", kAppImageBase + 0x001F'E000ULL, 4, 8},
      {"cross-PDPT", kAppImageBase + 0x3FFF'F000ULL, 3, 8},
  };

  for (const auto& wl : workloads) {
    FrameArena arena(wl.expected_app_frames + 16);
    LinearAddress4Level addr{wl.vaddr};
    assert(SetupPageMaps(arena, addr, wl.pages) == ErrorCode::kSuccess);
    assert(arena.AppFramesActive() == wl.expected_app_frames);
    assert(arena.tlb.size() == wl.pages);

    const ErrorCode err = CleanPageMaps(arena, addr, CleanOptions{});
    assert(err == ErrorCode::kSuccess);
    assert(arena.AppFramesActive() == 0);
    assert(arena.free_events.size() == wl.expected_app_frames);
    assert(arena.tlb.empty());
    assert(arena.storage[arena.pml4_frame_id][addr.parts.pml4].data == 0);

    // Verify strict post-order: the very last freed frame is always level 4 (PDPT),
    // and every level-1 data frame precedes the first level-4 frame.
    assert(arena.free_events.back().level == 4);
    for (size_t i = 0; i + 1 < arena.free_events.size(); ++i) {
      assert(arena.free_events[i].level <= 3);
    }

    // Idempotent second call
    assert(CleanPageMaps(arena, addr, CleanOptions{}) == ErrorCode::kSuccess);

    std::cout << "[Workload] " << std::setw(10) << wl.name
              << " pages=" << std::setw(4) << wl.pages
              << " freed=" << std::setw(4) << arena.free_events.size()
              << " active_after=" << arena.AppFramesActive()
              << " tlb_after=" << arena.tlb.size() << "\n";
  }

  // Multi-segment ELF with 2 MiB gap: 1 page at +0x0, 2 pages at +0x200000
  FrameArena gap_arena(32);
  assert(SetupPageMaps(gap_arena, LinearAddress4Level{kAppImageBase}, 1) == ErrorCode::kSuccess);
  assert(SetupPageMaps(gap_arena, LinearAddress4Level{kAppImageBase + 0x0020'0000ULL}, 2) ==
         ErrorCode::kSuccess);
  assert(gap_arena.AppFramesActive() == 7);  // 1 PDPT + 1 PD + 2 PT + 3 data
  assert(CleanPageMaps(gap_arena, LinearAddress4Level{kAppImageBase}, CleanOptions{}) ==
         ErrorCode::kSuccess);
  assert(gap_arena.AppFramesActive() == 0);
  assert(gap_arena.free_events.back().level == 4);
  std::cout << "[Workload]   2MiB-gap pages=   3 freed=   7 active_after=0 tlb_after=0\n";
}

void VerifyAuditPitfalls() {
  const LinearAddress4Level base{kAppImageBase};

  // C1: Missing PML4 present check (regression in 89b6e0c vs 4702a59)
  {
    FrameArena arena(16);
    assert(SetupPageMaps(arena, base, 2) == ErrorCode::kSuccess);
    assert(CleanPageMaps(arena, base, CleanOptions{}) == ErrorCode::kSuccess);

    CleanOptions day19a;
    day19a.check_pml4_present = false;
    assert(CleanPageMaps(arena, base, day19a) == ErrorCode::kNullPdpDeref);

    CleanOptions strict;
    strict.check_pml4_present = true;
    assert(CleanPageMaps(arena, base, strict) == ErrorCode::kSuccess);
    std::cout << "[Audit C1] double CleanPageMaps: day19a=kNullPdpDeref, strict=kSuccess\n";
  }

  // C2: Missing TLB flush
  {
    FrameArena arena(16);
    assert(SetupPageMaps(arena, base, 2) == ErrorCode::kSuccess);
    CleanOptions day19a;
    day19a.flush_tlb = false;
    assert(CleanPageMaps(arena, base, day19a) == ErrorCode::kSuccess);
    const size_t stale_day19a = arena.tlb.size();
    assert(stale_day19a == 2);

    FrameArena arena_s(16);
    assert(SetupPageMaps(arena_s, base, 2) == ErrorCode::kSuccess);
    assert(CleanPageMaps(arena_s, base, CleanOptions{}) == ErrorCode::kSuccess);
    assert(arena_s.tlb.empty());
    std::cout << "[Audit C2] stale TLB entries after free: day19a=" << stale_day19a
              << ", strict=0\n";
  }

  // C3: Pre-order vs Post-order
  {
    FrameArena arena_pre(16);
    assert(SetupPageMaps(arena_pre, base, 2) == ErrorCode::kSuccess);
    CleanOptions pre;
    pre.post_order = false;
    assert(CleanPageMaps(arena_pre, base, pre) == ErrorCode::kSuccess);
    assert(arena_pre.uaf_reads == 1);
    assert(arena_pre.AppFramesActive() == 3);  // 1 PT + 2 data leaked (pdp & pd freed)!

    FrameArena arena_post(16);
    assert(SetupPageMaps(arena_post, base, 2) == ErrorCode::kSuccess);
    assert(CleanPageMaps(arena_post, base, CleanOptions{}) == ErrorCode::kSuccess);
    assert(arena_post.uaf_reads == 0);
    assert(arena_post.AppFramesActive() == 0);
    std::cout << "[Audit C3] pre-order uaf=" << arena_pre.uaf_reads
              << " leaked=" << arena_pre.AppFramesActive()
              << ", post-order uaf=0 leaked=0\n";
  }

  // C4: Partial-load OOM leak + retry safety via page_map[i].data = 0
  {
    FrameArena arena_oom(5);  // 1 PML4 + 4 app frames -> fails on 5th (2nd data page)
    assert(SetupPageMaps(arena_oom, base, 2) == ErrorCode::kNoEnoughMemory);
    const size_t leaked_day19a = arena_oom.AppFramesActive();
    assert(leaked_day19a == 4);
    assert(CleanPageMaps(arena_oom, base, CleanOptions{}) == ErrorCode::kSuccess);
    assert(arena_oom.AppFramesActive() == 0);

    // Retry after simulated Free() failure: data=0 prevents double free
    FrameArena arena_retry(16);
    assert(SetupPageMaps(arena_retry, base, 2) == ErrorCode::kSuccess);
    arena_retry.fail_free_after = 1;
    CleanOptions deferred;
    deferred.defer_pml4_clear = true;
    deferred.clear_entry_data = true;
    assert(CleanPageMaps(arena_retry, base, deferred) == ErrorCode::kSimulatedFreeFailure);
    arena_retry.fail_free_after = -1;
    assert(CleanPageMaps(arena_retry, base, deferred) == ErrorCode::kSuccess);
    assert(arena_retry.AppFramesActive() == 0);
    assert(arena_retry.double_free_count == 0);

    // Without data=0 clearing, retry triggers double free!
    FrameArena arena_df(16);
    assert(SetupPageMaps(arena_df, base, 2) == ErrorCode::kSuccess);
    arena_df.fail_free_after = 1;
    CleanOptions no_clear;
    no_clear.defer_pml4_clear = true;
    no_clear.clear_entry_data = false;
    assert(CleanPageMaps(arena_df, base, no_clear) == ErrorCode::kSimulatedFreeFailure);
    arena_df.fail_free_after = -1;
    assert(CleanPageMaps(arena_df, base, no_clear) == ErrorCode::kDoubleFree);
    assert(arena_df.double_free_count == 1);
    std::cout << "[Audit C4] OOM leaked day19a=" << leaked_day19a
              << " strict=0; retry double_free (no_clear=1, clear=0)\n";
  }

  // C5: NX bit 63 division trap (4702a59) & PS=1 huge page guard
  {
    PageMapEntry nx_entry{kSimPhysBase | 0x003ULL | (1ULL << 63)};
    const uint64_t buggy_frame_id = nx_entry.data / kPageSize4K;
    const uint64_t safe_frame_id = nx_entry.PhysAddr() / kPageSize4K;
    assert(buggy_frame_id == 0x0008'0000'0000'0100ULL);
    assert(safe_frame_id == kSimPhysBase / kPageSize4K);

    // Build a huge-page (PS=1) entry at PD level (level 2)
    FrameArena arena_hp(16);
    auto [pdp_id, e1] = arena_hp.Allocate(4);
    auto [pd_id, e2] = arena_hp.Allocate(3);
    auto [huge_data_id, e3] = arena_hp.Allocate(2);
    assert(e1 == ErrorCode::kSuccess && e2 == ErrorCode::kSuccess && e3 == ErrorCode::kSuccess);
    PageMapEntry pml4_e{0};
    pml4_e.SetPhysAddr(arena_hp.PhysAddrOf(pdp_id));
    pml4_e.bits.present = 1;
    arena_hp.storage[arena_hp.pml4_frame_id][base.parts.pml4] = pml4_e;
    PageMapEntry pdp_e{0};
    pdp_e.SetPhysAddr(arena_hp.PhysAddrOf(pd_id));
    pdp_e.bits.present = 1;
    arena_hp.storage[pdp_id][0] = pdp_e;
    PageMapEntry pd_e{0};
    pd_e.SetPhysAddr(arena_hp.PhysAddrOf(huge_data_id));
    pd_e.bits.present = 1;
    pd_e.bits.huge_page = 1;
    arena_hp.storage[pd_id][0] = pd_e;

    CleanOptions no_hp;
    no_hp.handle_huge_page = false;
    no_hp.defer_pml4_clear = true;
    assert(CleanPageMaps(arena_hp, base, no_hp) == ErrorCode::kHugePageUnexpected);
    assert(arena_hp.huge_page_misrec_count == 1);

    assert(CleanPageMaps(arena_hp, base, CleanOptions{}) == ErrorCode::kSuccess);
    assert(arena_hp.AppFramesActive() == 0);
    std::cout << "[Audit C5] NX div trap=0x" << std::hex << buggy_frame_id
              << " vs safe=0x" << safe_frame_id << std::dec
              << "; huge_page misrec day19a=1 strict=0\n";
  }

  // C6: CR3 low-12-bit flags mask
  {
    FrameArena arena(16);
    assert(SetupPageMaps(arena, base, 1) == ErrorCode::kSuccess);
    CleanOptions day19a;
    day19a.mask_cr3_low12 = false;
    day19a.cr3_flags = 0x005;
    assert(CleanPageMaps(arena, base, day19a) == ErrorCode::kUnalignedCR3);

    CleanOptions strict;
    strict.mask_cr3_low12 = true;
    strict.cr3_flags = 0x005;
    assert(CleanPageMaps(arena, base, strict) == ErrorCode::kSuccess);
    assert(arena.AppFramesActive() == 0);
    std::cout << "[Audit C6] CR3 flags=0x005: day19a=kUnalignedCR3, strict=kSuccess\n";
  }
}

}  // namespace ch19_clean_pagemaps

int main() {
  ch19_clean_pagemaps::VerifyColumn19_2StructuredBindings();
  ch19_clean_pagemaps::VerifyWorkloadsAndPostOrder();
  ch19_clean_pagemaps::VerifyAuditPitfalls();
  std::cout << "ALL ch19_clean_pagemaps CHECKS PASSED!\n";
  return 0;
}
