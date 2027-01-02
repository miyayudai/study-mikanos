#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace ch19_app_loading {

constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kAppImageBase = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kBookDemoAddr = 0xFFFF'8000'FFFF'0000ULL;
constexpr uint64_t kLargeBssBytes = 3ULL * 1024ULL * 1024ULL;
constexpr uint32_t kEndOfClusterchain = 0x0FFF'FFFFu;

constexpr uint16_t kEtExec = 2;
constexpr uint16_t kEtRel = 1;
constexpr uint32_t kPtLoad = 1;

enum class ErrorCode {
  kSuccess = 0,
  kNoEnoughMemory = 12,
  kNoSuchTask = 22,
  kInvalidFormat = 23,
  kFrameTooSmall = 24,
  kLastOfCode = 25,
};

static_assert(static_cast<int>(ErrorCode::kNoSuchTask) == 22);
static_assert(static_cast<int>(ErrorCode::kInvalidFormat) == 23);
static_assert(static_cast<int>(ErrorCode::kFrameTooSmall) == 24);
static_assert(static_cast<int>(ErrorCode::kLastOfCode) == 25);

// Mirror of kernel/paging.hpp: LinearAddress4Level
union LinearAddress4Level {
  uint64_t value;
  struct {
    uint64_t offset : 12;
    uint64_t page : 9;
    uint64_t dir : 9;
    uint64_t pdp : 9;
    uint64_t pml4 : 9;
    uint64_t : 16;
  } parts;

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
};

static_assert(sizeof(LinearAddress4Level) == 8);

// Mirror of kernel/paging.hpp: PageMapEntry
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
    uint64_t : 3;
    uint64_t addr : 40;
    uint64_t : 12;
  } bits;
};

static_assert(sizeof(PageMapEntry) == 8);

constexpr uint64_t CalcPages4K(uint64_t memsz) noexcept {
  return memsz == 0 ? 0 : (memsz + kPageSize4K - 1) / kPageSize4K;
}

static_assert(CalcPages4K(0) == 0);
static_assert(CalcPages4K(1) == 1);
static_assert(CalcPages4K(4096) == 1);
static_assert(CalcPages4K(4097) == 2);
static_assert(CalcPages4K(kLargeBssBytes) == 768);

struct LoadSegmentSpec {
  uint32_t p_type;
  uint64_t p_vaddr;
  uint64_t p_filesz;
  uint64_t p_memsz;
};

struct FrameUsage {
  size_t data_pages = 0;
  size_t pdp_tables = 0;
  size_t pd_tables = 0;
  size_t pt_tables = 0;
  size_t total_allocated = 0;
  size_t total_freed = 0;
  size_t leaked = 0;
  ErrorCode error = ErrorCode::kSuccess;
  bool second_segment_below_base = false;
};

// Simulate fat::LoadFile() after commit d496eb8 (no offset parameter)
size_t SimulateLoadFile(std::vector<uint8_t>& dst,
                        const std::map<uint32_t, std::vector<uint8_t>>& clusters,
                        const std::map<uint32_t, uint32_t>& next_cluster,
                        uint32_t first_cluster) {
  auto is_valid = [](uint32_t c) {
    return c != 0 && c != kEndOfClusterchain;
  };
  uint32_t cluster = first_cluster;
  size_t written = 0;
  const size_t len = dst.size();

  while (is_valid(cluster)) {
    auto it = clusters.find(cluster);
    if (it == clusters.end()) break;
    const auto& blk = it->second;
    const size_t remain = len - written;
    if (blk.size() >= remain) {
      std::memcpy(dst.data() + written, blk.data(), remain);
      return len;
    }
    std::memcpy(dst.data() + written, blk.data(), blk.size());
    written += blk.size();
    auto nit = next_cluster.find(cluster);
    cluster = (nit == next_cluster.end()) ? kEndOfClusterchain : nit->second;
  }
  return written;
}

// Simulate LoadELF() + SetupPageMaps() + CleanPageMaps() frame balance
FrameUsage SimulateExecuteElf(uint16_t e_type,
                              const std::vector<LoadSegmentSpec>& segments,
                              size_t frame_budget = 4096,
                              int inject_oom_on_seg = -1) {
  FrameUsage u{};
  if (e_type != kEtExec) {
    u.error = ErrorCode::kInvalidFormat;
    return u;
  }
  const LoadSegmentSpec* first_load = nullptr;
  for (const auto& seg : segments) {
    if (seg.p_type == kPtLoad) {
      first_load = &seg;
      break;
    }
  }
  if (!first_load || first_load->p_vaddr < kAppImageBase) {
    u.error = ErrorCode::kInvalidFormat;
    return u;
  }

  std::set<int> pdp_set;
  std::set<std::pair<int, int>> pd_set;
  std::set<std::tuple<int, int, int>> pt_set;
  int load_idx = 0;

  for (const auto& seg : segments) {
    if (seg.p_type != kPtLoad) continue;
    if (load_idx > 0 && seg.p_vaddr < kAppImageBase) {
      u.second_segment_below_base = true;  // Audit E4
    }
    if (load_idx == inject_oom_on_seg) {
      u.error = ErrorCode::kNoEnoughMemory;
      u.leaked = u.total_allocated;  // Audit E2: no rollback on early return
      return u;
    }
    const size_t npages = static_cast<size_t>(CalcPages4K(seg.p_memsz));
    for (size_t i = 0; i < npages; ++i) {
      LinearAddress4Level va{seg.p_vaddr + i * kPageSize4K};
      const int pml4 = va.Part(4);
      const int pdp = va.Part(3);
      const int pd = va.Part(2);
      if (pdp_set.insert(pml4).second) ++u.pdp_tables;
      if (pd_set.insert({pml4, pdp}).second) ++u.pd_tables;
      if (pt_set.insert({pml4, pdp, pd}).second) ++u.pt_tables;
    }
    u.data_pages += npages;
    const size_t new_total = u.data_pages + u.pdp_tables + u.pd_tables + u.pt_tables;
    if (new_total > frame_budget) {
      u.error = ErrorCode::kNoEnoughMemory;
      u.leaked = u.total_allocated;
      return u;
    }
    u.total_allocated = new_total;
    ++load_idx;
  }

  // CleanPageMaps() frees all tables and data pages on normal exit
  u.total_freed = u.total_allocated;
  u.leaked = 0;
  return u;
}

}  // namespace ch19_app_loading

int main() {
  using namespace ch19_app_loading;

  // 1. Verify LinearAddress4Level index decomposition for day19a base & book example
  LinearAddress4Level base{kAppImageBase};
  assert(base.Part(4) == 256);
  assert(base.Part(3) == 0);
  assert(base.Part(2) == 0);
  assert(base.Part(1) == 0);
  assert(base.Part(0) == 0);

  LinearAddress4Level demo{kBookDemoAddr};
  assert(demo.Part(4) == 256);
  assert(demo.Part(3) == 3);
  assert(demo.Part(2) == 511);
  assert(demo.Part(1) == 496);
  assert(demo.Part(0) == 0);

  // 2. Verify fat::LoadFile() normal and truncated chain (Audit E1)
  std::map<uint32_t, std::vector<uint8_t>> clusters{
      {5, {0x7F, 'E', 'L', 'F'}},
      {8, {0x02, 0x01, 0x01, 0x00}},
  };
  std::map<uint32_t, uint32_t> next{{5, 8}, {8, kEndOfClusterchain}};
  std::vector<uint8_t> exact(6, 0);
  assert(SimulateLoadFile(exact, clusters, next, 5) == 6);
  assert(exact[0] == 0x7F && exact[1] == 'E' && exact[4] == 0x02 && exact[5] == 0x01);

  std::vector<uint8_t> too_big(12, 0);
  const size_t short_read = SimulateLoadFile(too_big, clusters, next, 5);
  assert(short_read == 8);  // Shorter than requested -> E1 if return value ignored

  // 3. Verify ELF header guards
  auto bad_type = SimulateExecuteElf(kEtRel, {{kPtLoad, kAppImageBase, 4096, 4096}});
  assert(bad_type.error == ErrorCode::kInvalidFormat);

  auto bad_base = SimulateExecuteElf(kEtExec, {{kPtLoad, 0x0010'0000ULL, 4096, 4096}});
  assert(bad_base.error == ErrorCode::kInvalidFormat);

  // 4. Verify normal rpn and apps/large (3 MiB .bss = 768 pages) allocation & cleanup balance
  auto rpn = SimulateExecuteElf(kEtExec, {{kPtLoad, kAppImageBase, 4096, 8192}});
  assert(rpn.error == ErrorCode::kSuccess);
  assert(rpn.data_pages == 2);
  assert(rpn.pdp_tables == 1 && rpn.pd_tables == 1 && rpn.pt_tables == 1);
  assert(rpn.total_allocated == 5 && rpn.total_freed == 5 && rpn.leaked == 0);

  auto large = SimulateExecuteElf(kEtExec, {{kPtLoad, kAppImageBase, 4096, kLargeBssBytes}});
  assert(large.error == ErrorCode::kSuccess);
  assert(large.data_pages == 768);
  assert(large.pdp_tables == 1 && large.pd_tables == 1 && large.pt_tables == 2);
  assert(large.total_allocated == 772 && large.total_freed == 772 && large.leaked == 0);

  // 5. Audit E2: mid-load OOM leaks frames from earlier PT_LOAD segments
  auto e2 = SimulateExecuteElf(
      kEtExec,
      {
          {kPtLoad, kAppImageBase, 4096, 512 * 1024},
          {kPtLoad, kAppImageBase + 0x0020'0000ULL, 4096, 512 * 1024},
      },
      4096,
      1);
  assert(e2.error == ErrorCode::kNoEnoughMemory);
  assert(e2.leaked == 131);  // 128 data + 1 PDP + 1 PD + 1 PT

  // 6. Audit E4: 2nd PT_LOAD below 0xffff800000000000 bypasses addr_first check
  auto e4 = SimulateExecuteElf(
      kEtExec,
      {
          {kPtLoad, kAppImageBase, 4096, 4096},
          {kPtLoad, 0x0000'0000'0010'0000ULL, 4096, 4096},
      });
  assert(e4.error == ErrorCode::kSuccess);
  assert(e4.second_segment_below_base);

  std::cout << "=== Chapter 19.3 App Loading Overview Verification (osbook_day19a) ===\n";
  std::cout << "base (0xffff800000000000): pml4=" << base.Part(4)
            << " pdp=" << base.Part(3) << " pd=" << base.Part(2) << " pt=" << base.Part(1) << "\n";
  std::cout << "demo (0xffff8000ffff0000): pml4=" << demo.Part(4)
            << " pdp=" << demo.Part(3) << " pd=" << demo.Part(2) << " pt=" << demo.Part(1) << "\n";
  std::cout << "fat::LoadFile exact=" << 6 << "B, short_read=" << short_read << "/12B (E1)\n";
  std::cout << "rpn:   data=" << rpn.data_pages << ", tables=3, total=" << rpn.total_allocated
            << ", leaked=" << rpn.leaked << "\n";
  std::cout << "large: data=" << large.data_pages << ", tables=4, total=" << large.total_allocated
            << ", leaked=" << large.leaked << "\n";
  std::cout << "audit E2 OOM mid-load leaked_frames=" << e2.leaked << "\n";
  std::cout << "audit E4 second_segment_below_base=" << (e4.second_segment_below_base ? "true" : "false") << "\n";
  std::cout << "ALL CHAPTER 19.3 CHECKS PASSED\n";
  return 0;
}
