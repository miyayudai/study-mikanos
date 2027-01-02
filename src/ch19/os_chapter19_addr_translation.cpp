#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace ch19_addr_translation {

// Fundamental x86-64 paging constants
constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kOffsetBits = 12ULL;
constexpr uint64_t kOffsetMask = kPageSize4K - 1ULL;  // 0xFFF
constexpr uint64_t kCanonicalSignMask = 1ULL << 47;
constexpr uint64_t kCanonicalUpperMask = 0xFFFF'0000'0000'0000ULL;
constexpr uint64_t kLowerHalfMax = 0x0000'7FFF'FFFF'FFFFULL;
constexpr uint64_t kHigherHalfMin = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kAppDay19aBase = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kAppDay19aDemoAddr = 0xFFFF'8000'FFFF'0000ULL;
constexpr uint64_t kKernelImageBase = 0x0000'0000'0010'0000ULL;

// CPU exception vectors
constexpr uint8_t kVecGP = 13;  // #GP General Protection Fault (non-canonical)
constexpr uint8_t kVecPF = 14;  // #PF Page Fault

// x86-64 Page Fault error code bits (Intel SDM Vol. 3A 4.7)
constexpr uint32_t kPfErrPresent = 1U << 0;  // 0: non-present, 1: protection violation
constexpr uint32_t kPfErrWrite = 1U << 1;    // 0: read, 1: write
constexpr uint32_t kPfErrUser = 1U << 2;     // 0: supervisor (Ring 0), 1: user (Ring 3)
constexpr uint32_t kPfErrInstr = 1U << 4;    // 0: data access, 1: instruction fetch

// 1. Canonical address check (48-bit virtual address with bits[63:48] sign extension)
enum class AddressSpaceZone {
  kLowerHalf,
  kNonCanonicalHole,
  kHigherHalf,
};

constexpr bool IsCanonicalAddress(uint64_t addr) noexcept {
  const uint64_t upper = addr & kCanonicalUpperMask;
  const bool bit47 = (addr & kCanonicalSignMask) != 0;
  return bit47 ? (upper == kCanonicalUpperMask) : (upper == 0ULL);
}

constexpr AddressSpaceZone ClassifyAddressZone(uint64_t addr) noexcept {
  if (!IsCanonicalAddress(addr)) {
    return AddressSpaceZone::kNonCanonicalHole;
  }
  return (addr <= kLowerHalfMax) ? AddressSpaceZone::kLowerHalf : AddressSpaceZone::kHigherHalf;
}

static_assert(IsCanonicalAddress(0x0000'0000'0000'0000ULL));
static_assert(IsCanonicalAddress(kKernelImageBase));
static_assert(IsCanonicalAddress(kLowerHalfMax));
static_assert(!IsCanonicalAddress(0x0000'8000'0000'0000ULL));
static_assert(!IsCanonicalAddress(0xFFFF'7FFF'FFFF'FFFFULL));
static_assert(IsCanonicalAddress(kHigherHalfMin));
static_assert(IsCanonicalAddress(kAppDay19aDemoAddr));
static_assert(IsCanonicalAddress(0xFFFF'FFFF'FFFF'FFFFULL));
static_assert(ClassifyAddressZone(kKernelImageBase) == AddressSpaceZone::kLowerHalf);
static_assert(ClassifyAddressZone(0x0000'8000'0000'0000ULL) == AddressSpaceZone::kNonCanonicalHole);
static_assert(ClassifyAddressZone(kAppDay19aBase) == AddressSpaceZone::kHigherHalf);

// 2. Column 19.1: IA-32e flat segmentation check (Logical -> Linear == Virtual)
constexpr uint64_t LogicalToLinear(uint64_t segment_base, uint64_t offset) noexcept {
  return segment_base + offset;
}

static_assert(LogicalToLinear(0ULL, 0x0010'4020ULL) == 0x0010'4020ULL);   // CS/DS/ES/SS base=0
static_assert(LogicalToLinear(0x0020'0000ULL, 0x28ULL) == 0x0020'0028ULL); // FS/GS TLS base != 0

// 3. Page Table Entry and single-level VPN -> PFN translation model
struct PageTableEntry {
  uint64_t pfn = 0;        // Physical Frame Number (phys_base >> 12)
  bool present = false;    // P (bit 0)
  bool writable = false;   // R/W (bit 1)
  bool user = false;       // U/S (bit 2)
  bool global = false;     // G (bit 8)
  bool no_exec = false;    // XD/NX (bit 63)
};

struct AccessRequest {
  bool is_write = false;
  bool is_user = false;
  bool is_exec = false;
};

struct TranslationResult {
  bool ok = false;
  uint8_t fault_vector = 0;
  uint32_t pf_error_code = 0;
  uint64_t vpn = 0;
  uint64_t offset = 0;
  uint64_t pfn = 0;
  uint64_t phys_addr = 0;
};

constexpr uint64_t ExtractVpn(uint64_t vaddr) noexcept {
  return vaddr >> kOffsetBits;
}

constexpr uint64_t ExtractOffset(uint64_t vaddr) noexcept {
  return vaddr & kOffsetMask;
}

class AddressSpace {
 public:
  explicit AddressSpace(uint64_t cr3_tag) : cr3_tag_(cr3_tag) {}

  uint64_t Cr3() const noexcept { return cr3_tag_; }

  void MapPage(uint64_t vaddr, uint64_t paddr,
               bool writable = true, bool user = true,
               bool global = false, bool no_exec = false) {
    assert(IsCanonicalAddress(vaddr));
    assert((vaddr & kOffsetMask) == 0);
    assert((paddr & kOffsetMask) == 0);
    pt_[ExtractVpn(vaddr)] = PageTableEntry{
        paddr >> kOffsetBits, true, writable, user, global, no_exec};
  }

  void RemapNoFlush(uint64_t vaddr, uint64_t new_paddr) {
    assert((vaddr & kOffsetMask) == 0);
    assert((new_paddr & kOffsetMask) == 0);
    auto it = pt_.find(ExtractVpn(vaddr));
    assert(it != pt_.end());
    it->second.pfn = new_paddr >> kOffsetBits;
  }

  TranslationResult Translate(uint64_t vaddr, AccessRequest req = {}) const {
    TranslationResult res{};
    if (!IsCanonicalAddress(vaddr)) {
      res.fault_vector = kVecGP;
      return res;
    }

    res.vpn = ExtractVpn(vaddr);
    res.offset = ExtractOffset(vaddr);

    auto it = pt_.find(res.vpn);
    if (it == pt_.end() || !it->second.present) {
      res.fault_vector = kVecPF;
      res.pf_error_code = (req.is_write ? kPfErrWrite : 0U) |
                          (req.is_user ? kPfErrUser : 0U) |
                          (req.is_exec ? kPfErrInstr : 0U);
      return res;
    }

    const PageTableEntry& e = it->second;
    const bool write_fault = req.is_write && !e.writable;
    const bool user_fault = req.is_user && !e.user;
    const bool exec_fault = req.is_exec && e.no_exec;
    if (write_fault || user_fault || exec_fault) {
      res.fault_vector = kVecPF;
      res.pf_error_code = kPfErrPresent |
                          (req.is_write ? kPfErrWrite : 0U) |
                          (req.is_user ? kPfErrUser : 0U) |
                          (req.is_exec ? kPfErrInstr : 0U);
      return res;
    }

    res.ok = true;
    res.pfn = e.pfn;
    res.phys_addr = (e.pfn << kOffsetBits) | res.offset;
    return res;
  }

 private:
  uint64_t cr3_tag_;
  std::unordered_map<uint64_t, PageTableEntry> pt_;
};

// 4. TLB cache simulator (demonstrates stale translation and INVLPG / CR3 flush)
struct TlbEntry {
  uint64_t vpn = 0;
  uint64_t pfn = 0;
  bool global = false;
  bool valid = false;
};

class SimpleTlb {
 public:
  void Insert(uint64_t vpn, uint64_t pfn, bool global = false) {
    for (auto& e : entries_) {
      if (e.valid && e.vpn == vpn) {
        e.pfn = pfn;
        e.global = global;
        return;
      }
    }
    entries_.push_back(TlbEntry{vpn, pfn, global, true});
  }

  bool Lookup(uint64_t vpn, uint64_t& pfn_out) const {
    for (const auto& e : entries_) {
      if (e.valid && e.vpn == vpn) {
        pfn_out = e.pfn;
        return true;
      }
    }
    return false;
  }

  void Invlpg(uint64_t vaddr) {
    const uint64_t vpn = ExtractVpn(vaddr);
    for (auto& e : entries_) {
      if (e.valid && e.vpn == vpn) {
        e.valid = false;
      }
    }
  }

  void FlushOnCr3Switch() {
    for (auto& e : entries_) {
      if (e.valid && !e.global) {
        e.valid = false;
      }
    }
  }

 private:
  std::vector<TlbEntry> entries_;
};

// 5. Cross-page access splitter (T3)
struct CrossPageSpan {
  uint64_t start_vaddr;
  uint64_t length;
  uint64_t first_vpn;
  uint64_t second_vpn;
  uint64_t first_chunk_bytes;
  uint64_t second_chunk_bytes;
  bool crosses_boundary;
};

constexpr CrossPageSpan AnalyzeCrossPage(uint64_t vaddr, uint64_t length) noexcept {
  const uint64_t offset = ExtractOffset(vaddr);
  const uint64_t avail = kPageSize4K - offset;
  if (length <= avail) {
    return {vaddr, length, ExtractVpn(vaddr), ExtractVpn(vaddr), length, 0ULL, false};
  }
  return {vaddr, length, ExtractVpn(vaddr), ExtractVpn(vaddr) + 1ULL,
          avail, length - avail, true};
}

static_assert(AnalyzeCrossPage(0x0040'1FF8ULL, 16ULL).crosses_boundary);
static_assert(AnalyzeCrossPage(0x0040'1FF8ULL, 16ULL).first_chunk_bytes == 8ULL);
static_assert(AnalyzeCrossPage(0x0040'1FF8ULL, 16ULL).second_chunk_bytes == 8ULL);
static_assert(!AnalyzeCrossPage(0x0040'1FF0ULL, 16ULL).crosses_boundary);

// 6. TLB Effective Access Time (EAT) formula
constexpr double EffectiveAccessTimeNs(
    double hit_rate, double t_tlb_ns = 1.0, double t_mem_ns = 80.0, int levels = 4) noexcept {
  const double hit_time = t_tlb_ns + t_mem_ns;
  const double miss_time = t_tlb_ns + static_cast<double>(levels + 1) * t_mem_ns;
  return hit_rate * hit_time + (1.0 - hit_rate) * miss_time;
}

}  // namespace ch19_addr_translation

int main() {
  using namespace ch19_addr_translation;

  std::cout << "=== Chapter 19.2: Virtual-to-Physical Address Translation ===\n";

  // 1. Canonical address verification (Column 19.1)
  const std::array<std::pair<uint64_t, bool>, 7> canonical_cases = {{
      {0x0000'0000'0010'0000ULL, true},   // kernel.elf (Lower half)
      {0x0000'7FFF'FFFF'FFFFULL, true},   // Upper bound of lower half
      {0x0000'8000'0000'0000ULL, false},  // Non-canonical hole start (#GP)
      {0xFFFF'7FFF'FFFF'FFFFULL, false},  // Non-canonical hole end (#GP)
      {0xFFFF'8000'0000'0000ULL, true},   // MikanOS day19a app base (Higher half)
      {0xFFFF'8000'FFFF'0000ULL, true},   // README / Ch19 demo address
      {0xFFFF'FFFF'FFFF'FFFFULL, true},   // Top of higher half
  }};
  for (const auto& [addr, expected] : canonical_cases) {
    assert(IsCanonicalAddress(addr) == expected);
  }
  std::cout << "[1] Column 19.1 canonical check: all " << canonical_cases.size()
            << " boundary addresses verified.\n";

  // 2. Two apps share the same virtual address 0xFFFF_8000_0000_0000 -> distinct physical frames
  AddressSpace app_a(0x0020'0000ULL);
  AddressSpace app_b(0x0030'0000ULL);
  app_a.MapPage(kAppDay19aBase, 0x0120'0000ULL, /*writable=*/true, /*user=*/true);
  app_b.MapPage(kAppDay19aBase, 0x0180'0000ULL, /*writable=*/true, /*user=*/true);
  app_a.MapPage(kKernelImageBase, kKernelImageBase, /*writable=*/true, /*user=*/false, /*global=*/true);

  const auto ta = app_a.Translate(kAppDay19aBase + 0x234ULL);
  const auto tb = app_b.Translate(kAppDay19aBase + 0x234ULL);
  assert(ta.ok && tb.ok);
  assert(ta.phys_addr == 0x0120'0234ULL);
  assert(tb.phys_addr == 0x0180'0234ULL);
  assert(ta.phys_addr != tb.phys_addr);
  std::cout << "[2] Multi-app isolation: same VA 0x" << std::hex << (kAppDay19aBase + 0x234ULL)
            << " -> AppA PA=0x" << ta.phys_addr << ", AppB PA=0x" << tb.phys_addr
            << std::dec << "\n";

  // 3. Hardware fault distinction: #GP (T1), #PF non-present (T2), #PF protection violation
  const auto f_gp = app_a.Translate(0x0000'8000'0000'0000ULL);
  assert(!f_gp.ok && f_gp.fault_vector == kVecGP);

  const auto f_np = app_a.Translate(kAppDay19aBase + 0x2000ULL, {true, true, false});
  assert(!f_np.ok && f_np.fault_vector == kVecPF && f_np.pf_error_code == (kPfErrWrite | kPfErrUser));

  const auto f_us = app_a.Translate(kKernelImageBase, {false, true, false});
  assert(!f_us.ok && f_us.fault_vector == kVecPF && f_us.pf_error_code == (kPfErrPresent | kPfErrUser));

  std::cout << "[3] Fault audit: non-canonical=#GP(" << int(f_gp.fault_vector)
            << "), unmapped=#PF(err=0x" << std::hex << f_np.pf_error_code
            << "), user->kernel=#PF(err=0x" << f_us.pf_error_code << std::dec << ")\n";

  // 4. Non-contiguous physical frames backing a contiguous 3 MiB virtual region (768 pages)
  AddressSpace large_app(0x0040'0000ULL);
  constexpr size_t kLargePages = 768;  // 3 MiB
  for (size_t i = 0; i < kLargePages; ++i) {
    // Deliberately fragmented physical frames spaced by 3 frames
    const uint64_t phys_frame = (0x2000ULL + i * 3ULL) * kPageSize4K;
    large_app.MapPage(kAppDay19aBase + i * kPageSize4K, phys_frame);
  }
  const auto l0 = large_app.Translate(kAppDay19aBase);
  const auto l1 = large_app.Translate(kAppDay19aBase + kPageSize4K);
  const auto l_last = large_app.Translate(kAppDay19aBase + (kLargePages - 1) * kPageSize4K + 0x567ULL);
  assert(l0.ok && l1.ok && l_last.ok);
  assert((l1.phys_addr - l0.phys_addr) == 3ULL * kPageSize4K);
  assert((l_last.phys_addr & kOffsetMask) == 0x567ULL);
  std::cout << "[4] Non-contiguous 3 MiB (768 pages) mapped seamlessly across fragmented frames.\n";

  // 5. Cross-page access (T3): 0x0040_1FF8 + 16 B -> 2 non-adjacent physical pages
  app_a.MapPage(0x0040'1000ULL, 0x0210'0000ULL);
  app_a.MapPage(0x0040'2000ULL, 0x0590'0000ULL);
  const auto span = AnalyzeCrossPage(0x0040'1FF8ULL, 16ULL);
  assert(span.crosses_boundary);
  const auto p_first = app_a.Translate(0x0040'1FF8ULL);
  const auto p_second = app_a.Translate(0x0040'2000ULL);
  assert(p_first.phys_addr == 0x0210'0FF8ULL);
  assert(p_second.phys_addr == 0x0590'0000ULL);
  std::cout << "[5] T3 cross-page 0x00401FF8+16B -> [0x" << std::hex << p_first.phys_addr
            << " (8B), 0x" << p_second.phys_addr << " (8B)]" << std::dec << "\n";

  // 6. TLB stale entry and INVLPG / CR3 flush (T6)
  SimpleTlb tlb;
  tlb.Insert(ExtractVpn(kAppDay19aBase), 0x0120'0000ULL >> kOffsetBits, false);
  tlb.Insert(ExtractVpn(kKernelImageBase), kKernelImageBase >> kOffsetBits, true);  // global=1

  app_a.RemapNoFlush(kAppDay19aBase, 0x0340'0000ULL);
  uint64_t cached_pfn = 0;
  assert(tlb.Lookup(ExtractVpn(kAppDay19aBase), cached_pfn));
  assert((cached_pfn << kOffsetBits) == 0x0120'0000ULL);  // STALE!

  tlb.FlushOnCr3Switch();  // Keeps global kernel entry, evicts non-global app entry
  assert(!tlb.Lookup(ExtractVpn(kAppDay19aBase), cached_pfn));
  assert(tlb.Lookup(ExtractVpn(kKernelImageBase), cached_pfn));
  const auto refreshed = app_a.Translate(kAppDay19aBase);
  assert(refreshed.phys_addr == 0x0340'0000ULL);
  std::cout << "[6] T6 TLB stale hit caught; CR3 flush evicted app entry while preserving G=1 kernel.\n";

  // 7. EAT calculation for 4-level paging with TLB
  const double eat_99 = EffectiveAccessTimeNs(0.99, 1.0, 80.0, 4);
  const double no_tlb = EffectiveAccessTimeNs(0.0, 0.0, 80.0, 4);
  assert(std::abs(eat_99 - 84.2) < 1e-9);
  assert(std::abs(no_tlb - 400.0) < 1e-9);
  std::cout << std::fixed << std::setprecision(2)
            << "[7] TLB EAT (L=4, h=99%): " << eat_99 << " ns vs no-TLB " << no_tlb
            << " ns (" << (no_tlb / eat_99) << "x speedup)\n";

  std::cout << "ALL CHAPTER 19.2 C++20 VERIFICATION TESTS PASSED!\n";
  return 0;
}
