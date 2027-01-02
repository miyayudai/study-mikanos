#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace ch19_higher_half {

constexpr uint64_t kCanonicalLowerEnd = 0x0000'7FFF'FFFF'FFFFULL;
constexpr uint64_t kNonCanonicalStart = 0x0000'8000'0000'0000ULL;
constexpr uint64_t kNonCanonicalEnd = 0xFFFF'7FFF'FFFF'FFFFULL;
constexpr uint64_t kCanonicalHigherStart = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kCanonicalHigherEnd = 0xFFFF'FFFF'FFFF'FFFFULL;
constexpr uint64_t kKernelIdentityEnd = 0x0000'000F'FFFF'FFFFULL;  // 64 GiB (PML4[0])
constexpr uint64_t kKernelCodeModelStart = 0xFFFF'FFFF'8000'0000ULL;  // -2 GiB (PML4[511])
constexpr uint64_t kAppImageBase = 0xFFFF'8000'0000'0000ULL;       // osbook_day19a actual
constexpr uint64_t kBookExampleBase = 0xFFFF'8000'FFFF'0000ULL;    // textbook reference example
constexpr uint64_t kLargeBssBytes = 3ULL * 1024ULL * 1024ULL;      // apps/large 3 MiB array
constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kPageSize2M = 2ULL * 1024ULL * 1024ULL;
constexpr uint64_t kSlotSize512G = 512ULL * 1024ULL * 1024ULL * 1024ULL;

constexpr uint64_t kCanonicalBit47 = 1ULL << 47;
constexpr uint64_t kCanonicalUpperMask = 0xFFFF'0000'0000'0000ULL;

constexpr bool IsCanonical48(uint64_t addr) noexcept {
  const uint64_t upper = addr & kCanonicalUpperMask;
  return (addr & kCanonicalBit47) ? (upper == kCanonicalUpperMask) : (upper == 0ULL);
}

enum class SpaceRegion {
  kLowerHalf,
  kNonCanonicalHole,
  kHigherHalf,
};

constexpr SpaceRegion ClassifyAddress(uint64_t addr) noexcept {
  if (!IsCanonical48(addr)) {
    return SpaceRegion::kNonCanonicalHole;
  }
  return (addr & kCanonicalBit47) ? SpaceRegion::kHigherHalf : SpaceRegion::kLowerHalf;
}

constexpr int Pml4Index(uint64_t addr) noexcept {
  return static_cast<int>((addr >> 39) & 0x1FFULL);
}

constexpr int PdpIndex(uint64_t addr) noexcept {
  return static_cast<int>((addr >> 30) & 0x1FFULL);
}

constexpr int PdIndex(uint64_t addr) noexcept {
  return static_cast<int>((addr >> 21) & 0x1FFULL);
}

constexpr int PtIndex(uint64_t addr) noexcept {
  return static_cast<int>((addr >> 12) & 0x1FFULL);
}

// Signed 32-bit relocation (R_X86_64_32S) representability check
constexpr bool FitsSigned32(uint64_t addr) noexcept {
  const int64_t s = static_cast<int64_t>(addr);
  return s >= std::numeric_limits<int32_t>::min() &&
         s <= std::numeric_limits<int32_t>::max();
}

// Unsigned 32-bit relocation (R_X86_64_32) representability check
constexpr bool FitsUnsigned32(uint64_t addr) noexcept {
  return addr <= std::numeric_limits<uint32_t>::max();
}

enum class CodeModel {
  kSmall,
  kMedium,
  kKernel,
  kLarge,
};

struct RelocationCheck {
  bool link_ok;
  std::string relocation_type;
  int load_imm_bytes;
};

RelocationCheck CheckCodeModelForBase(CodeModel model, uint64_t base_addr) {
  if (!IsCanonical48(base_addr)) {
    return {false, "NON_CANONICAL", 0};
  }
  switch (model) {
    case CodeModel::kSmall:
      return {FitsSigned32(base_addr) && FitsUnsigned32(base_addr), "R_X86_64_32 / PC32", 7};
    case CodeModel::kMedium:
      // Code still assumed in [0, 2 GiB) for small text references
      return {FitsUnsigned32(base_addr) && base_addr < 0x8000'0000ULL, "R_X86_64_32 + 64bit data", 7};
    case CodeModel::kKernel:
      return {base_addr >= kKernelCodeModelStart, "R_X86_64_32S (neg 2 GiB)", 7};
    case CodeModel::kLarge:
      return {true, "R_X86_64_64 (movabs)", 10};
  }
  return {false, "UNKNOWN", 0};
}

struct LoadSegment {
  uint64_t vaddr;
  uint64_t memsz;
  uint64_t filesz;
  std::string name;
};

enum class GuardStatus {
  kAccepted,
  kRejectInvalidFormat,
  kRejectNonCanonical,
  kRejectOverflow,
  kRejectLowerHalfBypass,
};

// Mirror of osbook_day19a terminal.cpp check (only first PT_LOAD) vs strict check (all PT_LOAD + e_entry)
GuardStatus ValidateDay19aNaive(const std::vector<LoadSegment>& segs, uint64_t e_entry) {
  if (segs.empty()) {
    return GuardStatus::kRejectInvalidFormat;
  }
  (void)e_entry;
  const uint64_t addr_first = segs.front().vaddr;
  if (addr_first < kCanonicalHigherStart) {
    return GuardStatus::kRejectInvalidFormat;
  }
  return GuardStatus::kAccepted;
}

GuardStatus ValidateStrictHigherHalf(const std::vector<LoadSegment>& segs, uint64_t e_entry) {
  if (segs.empty()) {
    return GuardStatus::kRejectInvalidFormat;
  }
  if (ClassifyAddress(e_entry) != SpaceRegion::kHigherHalf) {
    return GuardStatus::kRejectNonCanonical;
  }
  for (const auto& s : segs) {
    if (s.memsz == 0) continue;
    if (s.vaddr > kCanonicalHigherEnd - (s.memsz - 1)) {
      return GuardStatus::kRejectOverflow;
    }
    const uint64_t seg_end = s.vaddr + s.memsz - 1;
    if (ClassifyAddress(s.vaddr) != SpaceRegion::kHigherHalf ||
        ClassifyAddress(seg_end) != SpaceRegion::kHigherHalf) {
      return GuardStatus::kRejectLowerHalfBypass;
    }
  }
  return GuardStatus::kAccepted;
}

struct PageSpan {
  int num_4k_pages;
  int pt_tables;
  int pd_tables;
  int pdp_tables;
  int total_frames;
};

constexpr PageSpan EstimateFramesInSinglePml4Slot(uint64_t start_va, uint64_t memsz) noexcept {
  if (memsz == 0) return {0, 0, 0, 0, 0};
  const uint64_t first_page = start_va & ~(kPageSize4K - 1);
  const uint64_t last_page = (start_va + memsz - 1) & ~(kPageSize4K - 1);
  const uint64_t num_4k = (last_page - first_page) / kPageSize4K + 1;

  const uint64_t first_2m = start_va & ~(kPageSize2M - 1);
  const uint64_t last_2m = (start_va + memsz - 1) & ~(kPageSize2M - 1);
  const uint64_t num_pt = (last_2m - first_2m) / kPageSize2M + 1;

  const uint64_t page_1g = 1024ULL * 1024ULL * 1024ULL;
  const uint64_t first_1g = start_va & ~(page_1g - 1);
  const uint64_t last_1g = (start_va + memsz - 1) & ~(page_1g - 1);
  const uint64_t num_pd = (last_1g - first_1g) / page_1g + 1;

  constexpr int num_pdp = 1;
  return {
      static_cast<int>(num_4k),
      static_cast<int>(num_pt),
      static_cast<int>(num_pd),
      num_pdp,
      static_cast<int>(num_4k + num_pt + num_pd + num_pdp),
  };
}

}  // namespace ch19_higher_half

int main() {
  using namespace ch19_higher_half;

  // 1. Canonical split & address classification
  static_assert(ClassifyAddress(0x0000'0000'0010'0000ULL) == SpaceRegion::kLowerHalf);
  static_assert(ClassifyAddress(kCanonicalLowerEnd) == SpaceRegion::kLowerHalf);
  static_assert(ClassifyAddress(kNonCanonicalStart) == SpaceRegion::kNonCanonicalHole);
  static_assert(ClassifyAddress(kNonCanonicalEnd) == SpaceRegion::kNonCanonicalHole);
  static_assert(ClassifyAddress(kCanonicalHigherStart) == SpaceRegion::kHigherHalf);
  static_assert(ClassifyAddress(kBookExampleBase) == SpaceRegion::kHigherHalf);
  static_assert(ClassifyAddress(kCanonicalHigherEnd) == SpaceRegion::kHigherHalf);

  // Both actual day19a base and book reference base sit in PML4[256], disjoint from kernel PML4[0]
  static_assert(Pml4Index(kKernelIdentityEnd) == 0);
  static_assert(Pml4Index(kAppImageBase) == 256);
  static_assert(Pml4Index(kBookExampleBase) == 256);
  static_assert(PdpIndex(kBookExampleBase) == 3);
  static_assert(PdIndex(kBookExampleBase) == 511);
  static_assert(PtIndex(kBookExampleBase) == 496);
  static_assert(kSlotSize512G == 512ULL * 1024ULL * 1024ULL * 1024ULL);

  // 2. Code model / relocation checks (Audit H1 & H5)
  static_assert(!FitsSigned32(kAppImageBase));
  static_assert(!FitsUnsigned32(kAppImageBase));
  static_assert(FitsSigned32(kKernelCodeModelStart));

  const auto r_small = CheckCodeModelForBase(CodeModel::kSmall, kAppImageBase);
  const auto r_medium = CheckCodeModelForBase(CodeModel::kMedium, kAppImageBase);
  const auto r_kernel = CheckCodeModelForBase(CodeModel::kKernel, kAppImageBase);
  const auto r_large = CheckCodeModelForBase(CodeModel::kLarge, kAppImageBase);
  assert(!r_small.link_ok);
  assert(!r_medium.link_ok);
  assert(!r_kernel.link_ok);
  assert(r_large.link_ok && r_large.load_imm_bytes == 10);

  const auto r_linux_kernel = CheckCodeModelForBase(CodeModel::kKernel, kKernelCodeModelStart);
  assert(r_linux_kernel.link_ok && r_linux_kernel.load_imm_bytes == 7);

  // Code size overhead for movabs (10 B) vs lea [rip+disp32] (7 B)
  constexpr int kRefs = 100;
  constexpr int kExtraBytes = kRefs * (10 - 7);
  static_assert(kExtraBytes == 300);

  // 3. PT_LOAD validation guards (Audit H2 & H3)
  const std::vector<LoadSegment> ok_rpn = {
      {kAppImageBase, 8192ULL, 8192ULL, ".text+.rodata+.data"},
  };
  assert(ValidateDay19aNaive(ok_rpn, kAppImageBase + 0x100) == GuardStatus::kAccepted);
  assert(ValidateStrictHigherHalf(ok_rpn, kAppImageBase + 0x100) == GuardStatus::kAccepted);

  // Lower-half image rejected by both
  const std::vector<LoadSegment> bad_low = {
      {0x0000'0000'0010'0000ULL, 4096ULL, 4096ULL, "kernel_collision"},
  };
  assert(ValidateDay19aNaive(bad_low, 0x0000'0000'0010'0000ULL) == GuardStatus::kRejectInvalidFormat);
  assert(ValidateStrictHigherHalf(bad_low, 0x0000'0000'0010'0000ULL) == GuardStatus::kRejectNonCanonical);

  // Audit H3: second PT_LOAD bypasses day19a naive check!
  const std::vector<LoadSegment> bad_second_seg = {
      {kAppImageBase, 4096ULL, 4096ULL, ".text"},
      {0x0000'0000'0010'0000ULL, 4096ULL, 4096ULL, "evil_kernel_overwrite"},
  };
  assert(ValidateDay19aNaive(bad_second_seg, kAppImageBase + 0x20) == GuardStatus::kAccepted);
  assert(ValidateStrictHigherHalf(bad_second_seg, kAppImageBase + 0x20) == GuardStatus::kRejectLowerHalfBypass);

  // Audit H2: uint64 wrap-around past 0xFFFF_FFFF_FFFF_FFFF
  const std::vector<LoadSegment> bad_wrap = {
      {kCanonicalHigherEnd - 0x100ULL, 0x1000ULL, 0x1000ULL, "wraparound"},
  };
  assert(ValidateStrictHigherHalf(bad_wrap, kCanonicalHigherEnd - 0x100ULL) == GuardStatus::kRejectOverflow);

  // Non-canonical entry point rejected by strict validator
  assert(ValidateStrictHigherHalf(ok_rpn, kNonCanonicalStart) == GuardStatus::kRejectNonCanonical);

  // 4. Frame overhead for apps/large (3 MiB .bss starting at 0xFFFF_8000_0000_0000)
  constexpr PageSpan span_rpn = EstimateFramesInSinglePml4Slot(kAppImageBase, 8192ULL);
  constexpr PageSpan span_large = EstimateFramesInSinglePml4Slot(kAppImageBase, kLargeBssBytes);
  static_assert(span_rpn.num_4k_pages == 2 && span_rpn.total_frames == 5);
  static_assert(span_large.num_4k_pages == 768 && span_large.pt_tables == 2 && span_large.total_frames == 772);

  // 5. apps/large crossing 2 MiB boundary inside PML4[256], PDP[0], PD[0..1]
  static_assert(PdIndex(kAppImageBase) == 0);
  static_assert(PdIndex(kAppImageBase + kLargeBssBytes - 1) == 1);

  std::cout << "[ch19_higher_half] ALL CHECKS PASSED\n"
            << "  Kernel identity : 0x0000000000000000 - 0x" << std::hex << kKernelIdentityEnd
            << " (PML4[" << std::dec << Pml4Index(kKernelIdentityEnd) << "])\n"
            << "  App higher-half : 0x" << std::hex << kAppImageBase
            << " (PML4[" << std::dec << Pml4Index(kAppImageBase) << "])\n"
            << "  Book ref addr   : 0x" << std::hex << kBookExampleBase
            << " (PML4[" << std::dec << Pml4Index(kBookExampleBase) << "] PDP["
            << PdpIndex(kBookExampleBase) << "] PD[" << PdIndex(kBookExampleBase)
            << "] PT[" << PtIndex(kBookExampleBase) << "])\n"
            << "  large (3 MiB)   : " << span_large.num_4k_pages << " data + "
            << (span_large.total_frames - span_large.num_4k_pages) << " tables = "
            << span_large.total_frames << " frames\n"
            << "  mcmodel=large   : link_ok=" << (r_large.link_ok ? "true" : "false")
            << " (movabs " << r_large.load_imm_bytes << " B vs RIP-rel 7 B)\n";
  return 0;
}
