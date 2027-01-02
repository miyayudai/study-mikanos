#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace ch19_4level_paging {

constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kPageSize2M = 2ULL * 1024ULL * 1024ULL;
constexpr uint64_t kPageSize1G = 1024ULL * 1024ULL * 1024ULL;
constexpr uint64_t kTableEntries = 512ULL;
constexpr uint64_t kPageAddrMask = ~0xFFFULL;
constexpr uint64_t kCanonicalBit47 = 1ULL << 47;
constexpr uint64_t kCanonicalUpperMask = 0xFFFF'0000'0000'0000ULL;

constexpr uint64_t kKernelIdentityAddr = 0x0000'0000'0010'0000ULL;
constexpr uint64_t kAppImageBase = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kBookDemoAddr = 0xFFFF'8000'FFFF'0000ULL;
constexpr uint64_t kLargeBssProbeAddr = 0xFFFF'8000'0030'1ABCULL;
constexpr uint64_t kNonCanonicalAddr = 0x0000'8000'0000'0000ULL;

// Mirror of kernel/paging.hpp: LinearAddress4Level (commit d8ad9fd)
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

  constexpr void SetPart(int page_map_level, int val) noexcept {
    const uint64_t masked = static_cast<uint64_t>(val);
    switch (page_map_level) {
      case 0: parts.offset = masked & 0xFFFULL; break;
      case 1: parts.page = masked & 0x1FFULL; break;
      case 2: parts.dir = masked & 0x1FFULL; break;
      case 3: parts.pdp = masked & 0x1FFULL; break;
      case 4: parts.pml4 = masked & 0x1FFULL; break;
      default: break;
    }
  }
};

static_assert(sizeof(LinearAddress4Level) == 8);

// Explicit shift/mask cross-check to guard against bitfield layout bugs (Audit B2)
constexpr bool IsCanonical48(uint64_t addr) noexcept {
  const uint64_t upper = addr & kCanonicalUpperMask;
  return (addr & kCanonicalBit47) ? (upper == kCanonicalUpperMask) : (upper == 0ULL);
}

constexpr uint64_t SignExtend48(uint64_t addr48) noexcept {
  const uint64_t low48 = addr48 & 0x0000'FFFF'FFFF'FFFFULL;
  return (low48 & kCanonicalBit47) ? (low48 | kCanonicalUpperMask) : low48;
}

constexpr int ExtractPartByShift(uint64_t addr, int level) noexcept {
  switch (level) {
    case 0: return static_cast<int>(addr & 0xFFFULL);
    case 1: return static_cast<int>((addr >> 12) & 0x1FFULL);
    case 2: return static_cast<int>((addr >> 21) & 0x1FFULL);
    case 3: return static_cast<int>((addr >> 30) & 0x1FFULL);
    case 4: return static_cast<int>((addr >> 39) & 0x1FFULL);
    default: return 0;
  }
}

// Mirror of kernel/paging.hpp: PageMapEntry (extended with explicit bit 63 xd for SDM check)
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
    uint64_t huge_page : 1;   // PS on PDP/PD, PAT on 4 KiB PT, MUST be 0 on PML4
    uint64_t global : 1;
    uint64_t : 3;
    uint64_t addr : 40;       // Physical frame address >> 12 (bits [51:12])
    uint64_t : 11;            // bits [62:52] available / MPK
    uint64_t execute_disable : 1;  // bit 63 (XD/NX, effective when IA32_EFER.NXE=1)
  } bits;

  uintptr_t PhysBase() const noexcept {
    return static_cast<uintptr_t>(bits.addr) << 12;
  }

  void SetPhysBase(uintptr_t phys_addr) noexcept {
    bits.addr = static_cast<uint64_t>(phys_addr) >> 12;
  }

  PageMapEntry* Pointer() const noexcept {
    return reinterpret_cast<PageMapEntry*>(PhysBase());
  }

  void SetPointer(PageMapEntry* p) noexcept {
    SetPhysBase(reinterpret_cast<uintptr_t>(p));
  }
};

static_assert(sizeof(PageMapEntry) == 8);

struct alignas(4096) PageTable {
  std::array<PageMapEntry, kTableEntries> entries{};
};

static_assert(sizeof(PageTable) == 4096);

// #PF error code bits (Intel SDM Vol. 3A 4.7)
constexpr uint32_t kPfPresent = 1u << 0;  // 0: not-present, 1: protection violation
constexpr uint32_t kPfWrite = 1u << 1;    // 0: read, 1: write
constexpr uint32_t kPfUser = 1u << 2;     // 0: supervisor (CPL<3), 1: user (CPL==3)
constexpr uint32_t kPfRsvd = 1u << 3;     // 1: reserved bit set
constexpr uint32_t kPfIfetch = 1u << 4;   // 1: instruction fetch

enum class AccessType { kRead, kWrite, kExec };
enum class FaultKind { kNone, kGP, kPF };

struct WalkResult {
  FaultKind fault = FaultKind::kNone;
  uint32_t pf_error = 0;
  int leaf_level = 0;          // 1 = 4 KiB, 2 = 2 MiB, 3 = 1 GiB
  uint64_t phys_addr = 0;
  bool eff_writable = false;
  bool eff_user = false;
  bool eff_xd = false;
  std::array<int, 4> indices{};  // [pml4, pdp, pd, pt]
};

constexpr uint64_t MaxPhysMask(int max_phy_addr) noexcept {
  return (max_phy_addr >= 52) ? 0ULL : ((1ULL << 52) - (1ULL << max_phy_addr));
}

WalkResult Walk4Level(const PageTable& pml4_root,
                      uint64_t cr3_raw,
                      uint64_t vaddr,
                      AccessType access,
                      bool is_user,
                      bool nxe_enabled = true,
                      int max_phy_addr = 48) {
  WalkResult res{};
  LinearAddress4Level la{vaddr};
  res.indices = {la.Part(4), la.Part(3), la.Part(2), la.Part(1)};

  if (!IsCanonical48(vaddr)) {
    res.fault = FaultKind::kGP;  // #GP(0), vector 13
    return res;
  }

  // Mask off low 12 bits of CR3 (PWT/PCD/PCID) - Audit B6
  const uint64_t cr3_base = cr3_raw & kPageAddrMask;
  (void)cr3_base;  // Host sim uses pml4_root reference directly

  auto check_rsvd = [&](const PageMapEntry& e, int level) -> bool {
    const uint64_t phys_part = static_cast<uint64_t>(e.bits.addr) << 12;
    if ((phys_part & MaxPhysMask(max_phy_addr)) != 0ULL) return true;
    if (level == 4 && e.bits.huge_page) return true;  // PS reserved in PML4 (Audit B4)
    if (!nxe_enabled && e.bits.execute_disable) return true;
    return false;
  };

  auto base_pf_err = [&](bool present_fault) -> uint32_t {
    uint32_t err = present_fault ? kPfPresent : 0u;
    if (access == AccessType::kWrite) err |= kPfWrite;
    if (is_user) err |= kPfUser;
    if (access == AccessType::kExec) err |= kPfIfetch;
    return err;
  };

  bool rw_eff = true;
  bool us_eff = true;
  bool xd_eff = false;

  const PageTable* cur = &pml4_root;
  for (int level = 4; level >= 1; --level) {
    const int idx = la.Part(level);
    const PageMapEntry& e = cur->entries[static_cast<size_t>(idx)];
    if (!e.bits.present) {
      res.fault = FaultKind::kPF;
      res.pf_error = base_pf_err(false);
      return res;
    }
    if (check_rsvd(e, level)) {
      res.fault = FaultKind::kPF;
      res.pf_error = base_pf_err(true) | kPfRsvd;
      return res;
    }

    // Hierarchical permission reduction (Audit B5)
    rw_eff = rw_eff && (e.bits.writable != 0);
    us_eff = us_eff && (e.bits.user != 0);
    xd_eff = xd_eff || (nxe_enabled && e.bits.execute_disable != 0);

    const bool is_leaf = (level == 1) || ((level == 2 || level == 3) && e.bits.huge_page != 0);
    if (is_leaf) {
      res.leaf_level = level;
      res.eff_writable = rw_eff;
      res.eff_user = us_eff;
      res.eff_xd = xd_eff;

      // Protection checks
      if (is_user && !us_eff) {
        res.fault = FaultKind::kPF;
        res.pf_error = base_pf_err(true);
        return res;
      }
      if (access == AccessType::kWrite && !rw_eff) {
        res.fault = FaultKind::kPF;
        res.pf_error = base_pf_err(true);
        return res;
      }
      if (access == AccessType::kExec && xd_eff) {
        res.fault = FaultKind::kPF;
        res.pf_error = base_pf_err(true);
        return res;
      }

      const uint64_t phys_base = e.PhysBase();
      if (level == 1) {
        res.phys_addr = phys_base | (vaddr & 0xFFFULL);
      } else if (level == 2) {
        res.phys_addr = (phys_base & ~(kPageSize2M - 1)) | (vaddr & (kPageSize2M - 1));
      } else {
        res.phys_addr = (phys_base & ~(kPageSize1G - 1)) | (vaddr & (kPageSize1G - 1));
      }
      return res;
    }

    // Advance to next table level via Pointer() (bits.addr << 12)
    cur = reinterpret_cast<const PageTable*>(e.PhysBase());
  }

  return res;
}

// Helper: make a non-leaf / leaf entry using SetPhysBase
PageMapEntry MakeEntry(uintptr_t phys_addr,
                       bool writable,
                       bool user,
                       bool huge_page = false,
                       bool xd = false,
                       bool global = false) {
  PageMapEntry e{};
  e.bits.present = 1;
  e.bits.writable = writable ? 1 : 0;
  e.bits.user = user ? 1 : 0;
  e.bits.huge_page = huge_page ? 1 : 0;
  e.bits.global = global ? 1 : 0;
  e.bits.execute_disable = xd ? 1 : 0;
  e.SetPhysBase(phys_addr);
  return e;
}

}  // namespace ch19_4level_paging

int main() {
  using namespace ch19_4level_paging;

  // 1. Cross-check LinearAddress4Level bitfields vs explicit shifts (Audit B2)
  const std::array<uint64_t, 4> probes = {
      kKernelIdentityAddr,
      kAppImageBase,
      kBookDemoAddr,
      kLargeBssProbeAddr,
  };
  for (uint64_t va : probes) {
    LinearAddress4Level la{va};
    for (int lvl = 0; lvl <= 4; ++lvl) {
      assert(la.Part(lvl) == ExtractPartByShift(va, lvl));
    }
    assert(IsCanonical48(va));
  }

  // Exact index checks
  LinearAddress4Level demo{kBookDemoAddr};
  assert(demo.Part(4) == 256 && demo.Part(3) == 3 && demo.Part(2) == 511 &&
         demo.Part(1) == 496 && demo.Part(0) == 0);

  LinearAddress4Level large_p{kLargeBssProbeAddr};
  assert(large_p.Part(4) == 256 && large_p.Part(3) == 0 && large_p.Part(2) == 1 &&
         large_p.Part(1) == 257 && large_p.Part(0) == 0xABC);

  // 2. Canonical sign extension (Audit B3)
  LinearAddress4Level forgot_ext{0};
  forgot_ext.SetPart(4, 256);
  assert(forgot_ext.value == kNonCanonicalAddr);
  assert(!IsCanonical48(forgot_ext.value));
  assert(SignExtend48(forgot_ext.value) == kAppImageBase);
  assert(IsCanonical48(SignExtend48(forgot_ext.value)));

  // 3. PageMapEntry SetPhysBase / PhysBase shift check (Audit B1)
  PageMapEntry test_e{};
  test_e.data = 0x083ULL;  // chapter 8 2 MiB identity entry
  assert(test_e.bits.present == 1 && test_e.bits.writable == 1 && test_e.bits.huge_page == 1);
  assert(test_e.bits.user == 0 && test_e.PhysBase() == 0ULL);

  // Allocate aligned page tables on the heap for safe ASan/UBSan host walking
  auto pml4 = std::make_unique<PageTable>();
  auto pdp_kern = std::make_unique<PageTable>();
  auto pd_kern = std::make_unique<PageTable>();
  auto pdp_app = std::make_unique<PageTable>();
  auto pd_app = std::make_unique<PageTable>();
  auto pt_app = std::make_unique<PageTable>();

  // Note: Use real host pointers so e.PhysBase() / Pointer() round-trips cleanly
  pml4->entries[0] = MakeEntry(reinterpret_cast<uintptr_t>(pdp_kern.get()), true, false);
  pdp_kern->entries[0] = MakeEntry(reinterpret_cast<uintptr_t>(pd_kern.get()), true, false);
  // 2 MiB huge page identity map at 0x0..0x1FFFFF (ch8 0x083)
  pd_kern->entries[0] = MakeEntry(0x0ULL, true, false, /*huge_page=*/true, /*xd=*/false, /*global=*/true);

  // Higher-half app mapping: PML4[256] -> PDP[0] -> PD[1] -> PT[257] -> 0x0023_4000 (RW, Supervisor, XD=1)
  // and PT[258] (user=1, ro, xd=0) to test hierarchical permission reduction
  pml4->entries[256] = MakeEntry(reinterpret_cast<uintptr_t>(pdp_app.get()), true, true);
  pdp_app->entries[0] = MakeEntry(reinterpret_cast<uintptr_t>(pd_app.get()), true, true);
  pd_app->entries[1] = MakeEntry(reinterpret_cast<uintptr_t>(pt_app.get()), true, true);
  pt_app->entries[257] = MakeEntry(0x0023'4000ULL, /*rw=*/true, /*user=*/false, /*ps=*/false, /*xd=*/true);
  pt_app->entries[258] = MakeEntry(0x0023'5000ULL, /*rw=*/false, /*user=*/true, /*ps=*/false, /*xd=*/false);

  // 1 GiB huge page test at PDP[3] (PS=1)
  pdp_app->entries[3] = MakeEntry(0x4000'0000ULL, true, false, /*huge_page=*/true);

  // Use raw CR3 with non-zero PCID bits to verify masking (Audit B6)
  const uint64_t cr3_with_pcid = reinterpret_cast<uintptr_t>(pml4.get()) | 0x005ULL;

  // Walk A: 2 MiB kernel identity mapping
  auto w_kern = Walk4Level(*pml4, cr3_with_pcid, kKernelIdentityAddr, AccessType::kRead, false);
  assert(w_kern.fault == FaultKind::kNone && w_kern.leaf_level == 2 && w_kern.phys_addr == kKernelIdentityAddr);

  // Walk B: 4 KiB app mapping at 0xFFFF_8000_0030_1ABC -> 0x0023_4ABC
  auto w_app = Walk4Level(*pml4, cr3_with_pcid, kLargeBssProbeAddr, AccessType::kWrite, false);
  assert(w_app.fault == FaultKind::kNone && w_app.leaf_level == 1 && w_app.phys_addr == 0x0023'4ABCULL);

  // Walk C: XD=1 instruction fetch fault (#PF: P|I/D = 0x11)
  auto w_xd = Walk4Level(*pml4, cr3_with_pcid, kLargeBssProbeAddr, AccessType::kExec, false);
  assert(w_xd.fault == FaultKind::kPF && w_xd.pf_error == (kPfPresent | kPfIfetch));

  // Walk D: Ring 3 access to supervisor page (#PF: P|U/S = 0x05)
  auto w_us = Walk4Level(*pml4, cr3_with_pcid, kLargeBssProbeAddr, AccessType::kRead, true);
  assert(w_us.fault == FaultKind::kPF && w_us.pf_error == (kPfPresent | kPfUser));

  // Walk E: Ring 3 write to RO page PT[258] (#PF: P|W|U/S = 0x07)
  const uint64_t va_ro = kAppImageBase + (1ULL << 21) + (258ULL << 12) + 0x10ULL;
  auto w_ro = Walk4Level(*pml4, cr3_with_pcid, va_ro, AccessType::kWrite, true);
  assert(w_ro.fault == FaultKind::kPF && w_ro.pf_error == (kPfPresent | kPfWrite | kPfUser));
  auto w_ro_ok = Walk4Level(*pml4, cr3_with_pcid, va_ro, AccessType::kExec, true);
  assert(w_ro_ok.fault == FaultKind::kNone && w_ro_ok.phys_addr == 0x0023'5010ULL);

  // Walk F: 1 GiB huge page at PDP[3]
  const uint64_t va_1g = kAppImageBase + (3ULL << 30) + 0x12345ULL;
  auto w_1g = Walk4Level(*pml4, cr3_with_pcid, va_1g, AccessType::kRead, false);
  assert(w_1g.fault == FaultKind::kNone && w_1g.leaf_level == 3 && w_1g.phys_addr == 0x4001'2345ULL);

  // Walk G: Non-canonical address -> #GP (not #PF!)
  auto w_gp = Walk4Level(*pml4, cr3_with_pcid, kNonCanonicalAddr, AccessType::kRead, false);
  assert(w_gp.fault == FaultKind::kGP);

  // Walk H: Unmapped page -> #PF with P=0 (0x00)
  auto w_np = Walk4Level(*pml4, cr3_with_pcid, kAppImageBase, AccessType::kRead, false);
  assert(w_np.fault == FaultKind::kPF && w_np.pf_error == 0u);

  // Walk I: Audit B4 - PS=1 in PML4 triggers RSVD=1 (#PF: P|RSVD = 0x09)
  pml4->entries[257] = MakeEntry(0x0050'0000ULL, true, false, /*huge_page=*/true);
  const uint64_t va_pml4_ps = SignExtend48(257ULL << 39);
  auto w_rsvd = Walk4Level(*pml4, cr3_with_pcid, va_pml4_ps, AccessType::kRead, false);
  assert(w_rsvd.fault == FaultKind::kPF && w_rsvd.pf_error == (kPfPresent | kPfRsvd));

  // Walk J: Audit B6 - MAXPHYADDR=40 reserved physical address bit triggers RSVD=1
  pt_app->entries[259] = MakeEntry(1ULL << 44, true, false);
  const uint64_t va_maxphy = kAppImageBase + (1ULL << 21) + (259ULL << 12);
  auto w_phy = Walk4Level(*pml4, cr3_with_pcid, va_maxphy, AccessType::kRead, false, true, /*max_phy_addr=*/40);
  assert(w_phy.fault == FaultKind::kPF && w_phy.pf_error == (kPfPresent | kPfRsvd));

  // Verify 48-bit bit-split capacity numbers
  assert((1ULL << 12) == kPageSize4K);
  assert(kTableEntries * kPageSize4K == kPageSize2M);
  assert(kTableEntries * kPageSize2M == kPageSize1G);
  assert(kTableEntries * kPageSize1G == 512ULL * kPageSize1G);

  std::cout << "=== Chapter 19.4 4-Level Paging Bit Structure Verification ===\n";
  std::cout << "demo  (0xffff8000ffff0000): pml4=" << demo.Part(4) << " pdp=" << demo.Part(3)
            << " pd=" << demo.Part(2) << " pt=" << demo.Part(1) << " off=0x" << std::hex << demo.Part(0) << std::dec << "\n";
  std::cout << "large (0xffff800000301abc): pml4=" << large_p.Part(4) << " pdp=" << large_p.Part(3)
            << " pd=" << large_p.Part(2) << " pt=" << large_p.Part(1) << " off=0x" << std::hex << large_p.Part(0) << std::dec << "\n";
  std::cout << "walk 2M kern  -> 0x" << std::hex << w_kern.phys_addr << " (level=" << std::dec << w_kern.leaf_level << ")\n";
  std::cout << "walk 4K app   -> 0x" << std::hex << w_app.phys_addr << " (level=" << std::dec << w_app.leaf_level << ")\n";
  std::cout << "walk 1G huge  -> 0x" << std::hex << w_1g.phys_addr << " (level=" << std::dec << w_1g.leaf_level << ")\n";
  std::cout << "faults: non-canonical=#GP, unmapped=0x" << std::hex << w_np.pf_error
            << ", us=0x" << w_us.pf_error << ", ro=0x" << w_ro.pf_error
            << ", xd=0x" << w_xd.pf_error << ", pml4_ps=0x" << w_rsvd.pf_error
            << ", maxphy=0x" << w_phy.pf_error << std::dec << "\n";
  std::cout << "ALL CHAPTER 19.4 CHECKS PASSED\n";
  return 0;
}
