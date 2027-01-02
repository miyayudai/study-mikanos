#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace ch19_addr_collision {

// MikanOS osbook_day18d constants (kernel/paging.cpp & kernel/memory_manager.hpp)
constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kPageSize2M = 512ULL * kPageSize4K;
constexpr uint64_t kPageSize1G = 512ULL * kPageSize2M;
constexpr size_t kPageDirectoryCount = 64;
constexpr uint64_t kIdentityMappedBytes = kPageDirectoryCount * kPageSize1G;

// Exact image-base values from vendor/mikanos Makefiles
constexpr uint64_t kKernelImageBase = 0x0000'0000'0010'0000ULL;      // kernel/Makefile (day18d)
constexpr uint64_t kRpnDay18dImageBase = 0x0000'0000'0000'0000ULL;   // apps/rpn/Makefile (day18d)
constexpr uint64_t kAppDay19aImageBase = 0xffff'8000'0000'0000ULL;   // apps/Makefile.elfapp (day19a)
constexpr uint64_t kLargeBssBytes = 3ULL * 1024ULL * 1024ULL;        // apps/large/large.cpp (day19a)

static_assert(kPageSize4K == 4096ULL);
static_assert(kPageSize2M == 2ULL * 1024ULL * 1024ULL);
static_assert(kPageSize1G == 1024ULL * 1024ULL * 1024ULL);
static_assert(kIdentityMappedBytes == 64ULL * 1024ULL * 1024ULL * 1024ULL);
static_assert(kLargeBssBytes % kPageSize4K == 0);
static_assert(kLargeBssBytes / kPageSize4K == 768);
static_assert(kKernelImageBase == 1ULL * 1024ULL * 1024ULL);
static_assert((kAppDay19aImageBase >> 47) == 0x1FFFFULL);  // Canonical higher-half prefix

// 1. Half-open memory segment [start, start + size) and collision math
struct SegmentRange {
  std::string name;
  uint64_t start;
  uint64_t size;

  constexpr uint64_t End() const noexcept { return start + size; }
};

constexpr uint64_t OverlapBytes(uint64_t s1, uint64_t len1, uint64_t s2, uint64_t len2) noexcept {
  const uint64_t e1 = s1 + len1;
  const uint64_t e2 = s2 + len2;
  const uint64_t lo = (s1 > s2) ? s1 : s2;
  const uint64_t hi = (e1 < e2) ? e1 : e2;
  return (hi > lo) ? (hi - lo) : 0ULL;
}

static_assert(OverlapBytes(0x400000, 0x10000, 0x400000, 0x10000) == 0x10000);
static_assert(OverlapBytes(0x400000, 0x10000, 0x408000, 0x10000) == 0x8000);
static_assert(OverlapBytes(0x400000, 0x10000, 0x410000, 0x10000) == 0);
static_assert(OverlapBytes(0x000000, 0x01000, 0x000000, 0x02000) == 0x01000);

// 2. Simulated ELF64 layout comparing day18d raw file_buf jump vs PT_LOAD + .bss
struct ElfLoadSpec {
  uint64_t image_base;
  uint64_t p_offset;
  uint64_t p_vaddr;
  uint64_t p_filesz;
  uint64_t p_memsz;
  uint64_t e_entry;
};

struct RawVsLoadAudit {
  uint64_t raw_entry_offset_from_buf;
  uint64_t expected_entry_offset_from_seg;
  uint64_t bss_bytes_missing;
  bool entry_misaligned;
  bool bss_missing;
};

constexpr RawVsLoadAudit AuditDay18dRawExecution(const ElfLoadSpec& spec) noexcept {
  const uint64_t raw_off = spec.e_entry;
  const uint64_t seg_off = spec.p_offset + (spec.e_entry - spec.p_vaddr);
  const uint64_t bss = (spec.p_memsz > spec.p_filesz) ? (spec.p_memsz - spec.p_filesz) : 0ULL;
  return RawVsLoadAudit{
      raw_off,
      seg_off,
      bss,
      raw_off != seg_off,
      bss > 0,
  };
}

static_assert(AuditDay18dRawExecution({0x0, 0x1000, 0x0, 0x0800, 0x0B24, 0x0020}).entry_misaligned);
static_assert(AuditDay18dRawExecution({0x0, 0x1000, 0x0, 0x0800, 0x0B24, 0x0020}).bss_bytes_missing == 0x324);

// 3. Addressing mode resolution simulation
enum class AddressingMode {
  kAbsoluteFixed,
  kRelocationPatched,
  kRipRelativePIC,
};

struct AddressResolutionResult {
  uint64_t resolved_target;
  uint64_t expected_target;
  bool ok;
  bool code_modified;
  bool isolates_other_apps;
};

constexpr AddressResolutionResult ResolveDataReference(
    AddressingMode mode,
    uint64_t link_base,
    uint64_t load_base,
    uint64_t symbol_offset_from_base) noexcept {
  const uint64_t expected = load_base + symbol_offset_from_base;
  switch (mode) {
    case AddressingMode::kAbsoluteFixed: {
      const uint64_t resolved = link_base + symbol_offset_from_base;
      return {resolved, expected, resolved == expected, false, false};
    }
    case AddressingMode::kRelocationPatched: {
      const int64_t delta = static_cast<int64_t>(load_base) - static_cast<int64_t>(link_base);
      const uint64_t resolved = static_cast<uint64_t>(
          static_cast<int64_t>(link_base + symbol_offset_from_base) + delta);
      return {resolved, expected, resolved == expected, delta != 0, false};
    }
    case AddressingMode::kRipRelativePIC: {
      // Assumes instruction and symbol move together by the same load_base - link_base delta.
      const uint64_t resolved = load_base + symbol_offset_from_base;
      return {resolved, expected, resolved == expected, false, false};
    }
  }
  return {0, expected, false, false, false};
}

static_assert(!ResolveDataReference(AddressingMode::kAbsoluteFixed, 0x0, 0x01234000, 0x2000).ok);
static_assert(ResolveDataReference(AddressingMode::kAbsoluteFixed, 0x400000, 0x400000, 0x2000).ok);
static_assert(ResolveDataReference(AddressingMode::kRelocationPatched, 0x0, 0x01234000, 0x2000).ok);
static_assert(ResolveDataReference(AddressingMode::kRelocationPatched, 0x0, 0x01234000, 0x2000).code_modified);
static_assert(ResolveDataReference(AddressingMode::kRipRelativePIC, 0x0, 0x01234000, 0x2000).ok);
static_assert(!ResolveDataReference(AddressingMode::kRipRelativePIC, 0x0, 0x01234000, 0x2000).isolates_other_apps);

// 4. Simulated rpn stack out-of-bounds corruption inside a shared flat physical space
struct FlatMemorySandbox {
  // Layout: [0..63] = adjacent kernel/app canary data, [64..863] = stack[100] (800B), [864..927] = trailing data
  static constexpr size_t kCanaryBefore = 64;
  static constexpr size_t kStackElements = 100;
  static constexpr size_t kStackOffset = kCanaryBefore;
  static constexpr size_t kStackBytes = kStackElements * sizeof(int64_t);
  static constexpr size_t kCanaryAfter = 64;
  static constexpr uint8_t kCanaryPattern = 0xA5;

  std::array<uint8_t, kCanaryBefore + kStackBytes + kCanaryAfter> mem{};

  FlatMemorySandbox() { mem.fill(kCanaryPattern); }

  bool WriteStackSlot(int64_t stack_ptr, int64_t value) {
    const int64_t byte_off = static_cast<int64_t>(kStackOffset) + stack_ptr * static_cast<int64_t>(sizeof(int64_t));
    assert(byte_off >= 0 && static_cast<size_t>(byte_off) + sizeof(int64_t) <= mem.size());
    for (size_t i = 0; i < sizeof(int64_t); ++i) {
      mem[static_cast<size_t>(byte_off) + i] = static_cast<uint8_t>((static_cast<uint64_t>(value) >> (i * 8)) & 0xFFU);
    }
    return stack_ptr < 0 || static_cast<size_t>(stack_ptr) >= kStackElements;
  }

  size_t CountCorruptedCanaryBytes() const {
    size_t corrupted = 0;
    for (size_t i = 0; i < kCanaryBefore; ++i) {
      if (mem[i] != kCanaryPattern) ++corrupted;
    }
    for (size_t i = kStackOffset + kStackBytes; i < mem.size(); ++i) {
      if (mem[i] != kCanaryPattern) ++corrupted;
    }
    return corrupted;
  }
};

// 5. External fragmentation simulator (contiguous physical vs paged non-contiguous)
struct FragmentationResult {
  size_t total_free_frames;
  size_t max_contiguous_free;
  bool contiguous_alloc_ok;
  bool paged_alloc_ok;
};

FragmentationResult AnalyzeFragmentation(const std::vector<bool>& allocated, size_t needed_frames) {
  size_t total_free = 0;
  size_t cur_run = 0;
  size_t max_run = 0;
  for (bool busy : allocated) {
    if (!busy) {
      ++total_free;
      ++cur_run;
      max_run = std::max(max_run, cur_run);
    } else {
      cur_run = 0;
    }
  }
  return {
      total_free,
      max_run,
      max_run >= needed_frames,
      total_free >= needed_frames,
  };
}

}  // namespace ch19_addr_collision

int main() {
  using namespace ch19_addr_collision;

  std::cout << "=== Chapter 19.1: Executable Files & Memory Addresses (No Paging) ===\n";

  // 1. Identity paging baseline (osbook_day18d)
  std::cout << "[1] osbook_day18d identity map: "
            << kPageDirectoryCount << " PDs x 1 GiB = "
            << (kIdentityMappedBytes / kPageSize1G) << " GiB"
            << " (4KiB=" << kPageSize4K << ", 2MiB=" << kPageSize2M << ")\n";
  std::cout << "    kernel --image-base=0x" << std::hex << kKernelImageBase
            << ", rpn(day18d)=0x" << kRpnDay18dImageBase
            << ", elfapp(day19a)=0x" << kAppDay19aImageBase << std::dec << "\n";

  // 2. Collision matrix across flat physical memory segments
  const std::vector<SegmentRange> segments = {
      {"Low/NULL+IVT", 0x000000ULL, 0x001000ULL},
      {"kernel.elf", kKernelImageBase, 0x080000ULL},
      {"AppA (0x400000)", 0x400000ULL, 0x020000ULL},
      {"AppB (0x400000)", 0x400000ULL, 0x020000ULL},
      {"AppC (0x410000)", 0x410000ULL, 0x020000ULL},
      {"large (3MiB)", 0x400000ULL, kLargeBssBytes},
  };

  size_t collisions = 0;
  for (size_t i = 0; i < segments.size(); ++i) {
    for (size_t j = i + 1; j < segments.size(); ++j) {
      const uint64_t ov = OverlapBytes(segments[i].start, segments[i].size,
                                       segments[j].start, segments[j].size);
      if (ov > 0) {
        ++collisions;
        std::cout << "    COLLISION: " << segments[i].name << " <-> " << segments[j].name
                  << " overlap=" << ov << " B\n";
      }
    }
  }
  assert(collisions == 6);
  assert(OverlapBytes(kKernelImageBase, 0x080000ULL, 0x400000ULL, 0x020000ULL) == 0);
  std::cout << "[2] Collision matrix verified: " << collisions << " overlapping pairs detected.\n";

  // 3. P1: day18d ExecuteFile raw file_buf + e_entry vs PT_LOAD + .bss
  const ElfLoadSpec rpn_spec{0x0, 0x1000, 0x0, 0x0800, 0x0B24, 0x0020};
  const auto raw_audit = AuditDay18dRawExecution(rpn_spec);
  assert(raw_audit.entry_misaligned);
  assert(raw_audit.raw_entry_offset_from_buf == 0x0020);
  assert(raw_audit.expected_entry_offset_from_seg == 0x1020);
  assert(raw_audit.bss_missing);
  assert(raw_audit.bss_bytes_missing == 0x324);  // stack_ptr (4B) + stack[100] (800B) = 804B = 0x324
  std::cout << "[3] P1 raw ExecuteFile mismatch: raw_off=0x" << std::hex
            << raw_audit.raw_entry_offset_from_buf << " vs expected=0x"
            << raw_audit.expected_entry_offset_from_seg << ", missing_bss="
            << std::dec << raw_audit.bss_bytes_missing << " B\n";

  // 4. Addressing modes comparison (link_base=0x0, load_base=0x01234000, sym=0x2000)
  const auto m_abs = ResolveDataReference(AddressingMode::kAbsoluteFixed, 0x0, 0x01234000, 0x2000);
  const auto m_rel = ResolveDataReference(AddressingMode::kRelocationPatched, 0x0, 0x01234000, 0x2000);
  const auto m_pic = ResolveDataReference(AddressingMode::kRipRelativePIC, 0x0, 0x01234000, 0x2000);
  assert(!m_abs.ok && m_abs.resolved_target == 0x2000 && m_abs.expected_target == 0x01236000);
  assert(m_rel.ok && m_rel.code_modified && !m_rel.isolates_other_apps);
  assert(m_pic.ok && !m_pic.code_modified && !m_pic.isolates_other_apps);
  std::cout << "[4] Addressing modes: Absolute=" << (m_abs.ok ? "OK" : "FAIL")
            << ", Reloc=" << (m_rel.ok ? "OK(mutates_code)" : "FAIL")
            << ", RIP-PIC=" << (m_pic.ok ? "OK(no_isolation)" : "FAIL") << "\n";

  // 5. P5: rpn stack_ptr out-of-bounds corruption onto adjacent memory in flat space
  FlatMemorySandbox sandbox;
  const bool oob_under = sandbox.WriteStackSlot(-1, static_cast<int64_t>(0xDEADBEEF12345678ULL));
  const bool oob_over = sandbox.WriteStackSlot(100, static_cast<int64_t>(0xCAFEBABE87654321ULL));
  assert(oob_under && oob_over);
  const size_t corrupted = sandbox.CountCorruptedCanaryBytes();
  assert(corrupted == 16);
  std::cout << "[5] P5 rpn OOB corruption: stack_ptr=-1 and stack_ptr=100 corrupted "
            << corrupted << " canary bytes.\n";

  // 6. P4: External fragmentation on 3 MiB (768 frames) allocation
  // Build 1280-frame (5 MiB) region with 5 x 205=1025 free frames split by 4 busy frames -> max run 205 < 768
  std::vector<bool> frames(1280, false);
  for (size_t b : {size_t{256}, size_t{512}, size_t{768}, size_t{1024}}) {
    frames[b] = true;
  }
  const auto frag = AnalyzeFragmentation(frames, 768);
  assert(frag.total_free_frames == 1276);
  assert(frag.max_contiguous_free == 256);
  assert(!frag.contiguous_alloc_ok);
  assert(frag.paged_alloc_ok);
  std::cout << "[6] P4 fragmentation (3 MiB = 768 frames): total_free=" << frag.total_free_frames
            << ", max_contig=" << frag.max_contiguous_free
            << ", contiguous=" << (frag.contiguous_alloc_ok ? "OK" : "FAIL")
            << ", paged=" << (frag.paged_alloc_ok ? "OK" : "FAIL") << "\n";

  std::cout << "ALL CHAPTER 19.1 C++20 VERIFICATION TESTS PASSED!\n";
  return 0;
}
