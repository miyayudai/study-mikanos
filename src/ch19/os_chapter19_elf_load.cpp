#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace ch19_elf_load {

constexpr uint64_t kPageSize4K = 4096ULL;
constexpr uint64_t kPageMask4K = kPageSize4K - 1ULL;
constexpr uint64_t kAppImageBase = 0xFFFF'8000'0000'0000ULL;
constexpr uint64_t kCanonicalHigherEnd = 0xFFFF'FFFF'FFFF'FFFFULL;

constexpr uint16_t kEtNone = 0;
constexpr uint16_t kEtRel = 1;
constexpr uint16_t kEtExec = 2;
constexpr uint16_t kEtDyn = 3;
constexpr uint16_t kEtCore = 4;

constexpr uint32_t kPtNull = 0;
constexpr uint32_t kPtLoad = 1;
constexpr uint32_t kPtDynamic = 2;
constexpr uint32_t kPtNote = 4;

constexpr uint32_t kPfX = 1;
constexpr uint32_t kPfW = 2;
constexpr uint32_t kPfR = 4;

struct Elf64Ehdr {
  uint8_t e_ident[16];
  uint16_t e_type;
  uint16_t e_machine;
  uint32_t e_version;
  uint64_t e_entry;
  uint64_t e_phoff;
  uint64_t e_shoff;
  uint32_t e_flags;
  uint16_t e_ehsize;
  uint16_t e_phentsize;
  uint16_t e_phnum;
  uint16_t e_shentsize;
  uint16_t e_shnum;
  uint16_t e_shstrndx;
};

struct Elf64Phdr {
  uint32_t p_type;
  uint32_t p_flags;
  uint64_t p_offset;
  uint64_t p_vaddr;
  uint64_t p_paddr;
  uint64_t p_filesz;
  uint64_t p_memsz;
  uint64_t p_align;
};

static_assert(sizeof(Elf64Ehdr) == 64);
static_assert(sizeof(Elf64Phdr) == 56);

enum class LoadError {
  kSuccess = 0,
  kInvalidFormat,
  kFrameTooSmall,
  kBadPhdrBounds,
  kBadFileBounds,
  kInvalidMemSize,
  kNonHigherHalfSegment,
  kOverflow,
  kNoLoadSegment,
};

constexpr bool IsCanonicalHigherHalf(uint64_t addr) noexcept {
  return addr >= kAppImageBase && (addr & 0xFFFF'0000'0000'0000ULL) == 0xFFFF'0000'0000'0000ULL;
}

// osbook_day19a CopyLoadSegments formula (assumes 4 KiB-aligned p_vaddr)
constexpr uint64_t NumPagesDay19a(uint64_t p_memsz) noexcept {
  return (p_memsz + kPageMask4K) / kPageSize4K;
}

// Exact page-count formula handling unaligned p_vaddr
constexpr uint64_t NumPagesExact(uint64_t p_vaddr, uint64_t p_memsz) noexcept {
  if (p_memsz == 0) {
    return 0;
  }
  const uint64_t page_offset = p_vaddr & kPageMask4K;
  return (page_offset + p_memsz + kPageMask4K) / kPageSize4K;
}

// Alternative equivalent calculation using page-aligned start & end
constexpr uint64_t NumPagesExactSpan(uint64_t p_vaddr, uint64_t p_memsz) noexcept {
  if (p_memsz == 0) {
    return 0;
  }
  const uint64_t first_page = p_vaddr & ~kPageMask4K;
  const uint64_t last_page = (p_vaddr + p_memsz - 1ULL) & ~kPageMask4K;
  return (last_page - first_page) / kPageSize4K + 1ULL;
}

// Commit 4702a59 CalcLoadAddressRange: allocates a single contiguous range [first, last)
struct RangePages {
  uint64_t first_vaddr;
  uint64_t last_vaddr;
  uint64_t pages_bulk;
  uint64_t pages_per_segment;
};

RangePages CompareBulkVsPerSegment(const std::vector<Elf64Phdr>& phdrs) {
  uint64_t first = std::numeric_limits<uint64_t>::max();
  uint64_t last = 0;
  std::unordered_map<uint64_t, bool> unique_pages;

  for (const auto& p : phdrs) {
    if (p.p_type != kPtLoad || p.p_memsz == 0) {
      continue;
    }
    first = std::min(first, p.p_vaddr);
    last = std::max(last, p.p_vaddr + p.p_memsz);
    const uint64_t fp = p.p_vaddr & ~kPageMask4K;
    const uint64_t lp = (p.p_vaddr + p.p_memsz - 1ULL) & ~kPageMask4K;
    for (uint64_t addr = fp; addr <= lp; addr += kPageSize4K) {
      unique_pages[addr] = true;
    }
  }
  if (first == std::numeric_limits<uint64_t>::max()) {
    return {0, 0, 0, 0};
  }
  const uint64_t bulk = NumPagesExact(first, last - first);
  return {first, last, bulk, static_cast<uint64_t>(unique_pages.size())};
}

// Simulated virtual page table backing store (key = page-aligned virtual address)
struct SimAddressSpace {
  std::unordered_map<uint64_t, std::array<uint8_t, kPageSize4K>> pages;
  size_t max_frames = 1024;
  size_t allocated_frames = 0;
  size_t map_reuse_hits = 0;
  size_t page_faults = 0;
  size_t total_copied_bytes = 0;
  size_t total_zeroed_bytes = 0;

  LoadError SetupPageMaps(uint64_t start_vaddr, uint64_t num_4kpages) {
    const uint64_t base_page = start_vaddr & ~kPageMask4K;
    for (uint64_t i = 0; i < num_4kpages; ++i) {
      const uint64_t va = base_page + i * kPageSize4K;
      if (pages.find(va) != pages.end()) {
        ++map_reuse_hits;  // idempotent SetNewPageMapIfNotPresent
        continue;
      }
      if (allocated_frames >= max_frames) {
        return LoadError::kFrameTooSmall;
      }
      std::array<uint8_t, kPageSize4K> zero{};
      zero.fill(0xAA);  // Poison pre-zero value to verify .bss zero-clear
      pages.emplace(va, zero);
      ++allocated_frames;
    }
    return LoadError::kSuccess;
  }

  void FreePages(const std::vector<uint64_t>& page_vas) {
    for (uint64_t va : page_vas) {
      if (pages.erase(va) > 0) {
        --allocated_frames;
      }
    }
  }

  bool WriteBytes(uint64_t dst_vaddr, const uint8_t* src, size_t len) {
    for (size_t i = 0; i < len; ++i) {
      const uint64_t va = dst_vaddr + i;
      const uint64_t page_va = va & ~kPageMask4K;
      const size_t off = static_cast<size_t>(va & kPageMask4K);
      auto it = pages.find(page_va);
      if (it == pages.end()) {
        ++page_faults;
        return false;
      }
      it->second[off] = src ? src[i] : 0;
    }
    return true;
  }

  uint8_t ReadByte(uint64_t vaddr) const {
    const uint64_t page_va = vaddr & ~kPageMask4K;
    const size_t off = static_cast<size_t>(vaddr & kPageMask4K);
    const auto it = pages.find(page_va);
    assert(it != pages.end());
    return it->second[off];
  }
};

struct ElfImage {
  std::vector<uint8_t> bytes;
};

ElfImage BuildSyntheticElf(uint16_t e_type, uint64_t e_entry,
                           const std::vector<Elf64Phdr>& phdrs,
                           const std::vector<std::vector<uint8_t>>& payloads) {
  assert(phdrs.size() == payloads.size());
  uint64_t total_size = sizeof(Elf64Ehdr) + phdrs.size() * sizeof(Elf64Phdr);
  for (size_t i = 0; i < phdrs.size(); ++i) {
    total_size = std::max(total_size, phdrs[i].p_offset + payloads[i].size());
  }
  ElfImage img;
  img.bytes.assign(static_cast<size_t>(total_size), 0);

  Elf64Ehdr eh{};
  eh.e_ident[0] = 0x7F;
  eh.e_ident[1] = 'E';
  eh.e_ident[2] = 'L';
  eh.e_ident[3] = 'F';
  eh.e_ident[4] = 2;  // ELFCLASS64
  eh.e_ident[5] = 1;  // ELFDATA2LSB
  eh.e_type = e_type;
  eh.e_machine = 62;  // EM_X86_64
  eh.e_version = 1;
  eh.e_entry = e_entry;
  eh.e_phoff = sizeof(Elf64Ehdr);
  eh.e_ehsize = sizeof(Elf64Ehdr);
  eh.e_phentsize = sizeof(Elf64Phdr);
  eh.e_phnum = static_cast<uint16_t>(phdrs.size());
  std::memcpy(img.bytes.data(), &eh, sizeof(eh));

  for (size_t i = 0; i < phdrs.size(); ++i) {
    const size_t off = sizeof(Elf64Ehdr) + i * sizeof(Elf64Phdr);
    std::memcpy(img.bytes.data() + off, &phdrs[i], sizeof(Elf64Phdr));
    if (!payloads[i].empty()) {
      std::memcpy(img.bytes.data() + phdrs[i].p_offset, payloads[i].data(), payloads[i].size());
    }
  }
  return img;
}

uint64_t GetFirstLoadAddress(const ElfImage& img) {
  Elf64Ehdr eh{};
  std::memcpy(&eh, img.bytes.data(), sizeof(eh));
  for (uint16_t i = 0; i < eh.e_phnum; ++i) {
    Elf64Phdr ph{};
    std::memcpy(&ph, img.bytes.data() + eh.e_phoff + i * sizeof(Elf64Phdr), sizeof(ph));
    if (ph.p_type != kPtLoad) continue;
    return ph.p_vaddr;
  }
  return 0;
}

// Mirror of osbook_day19a LoadELF + CopyLoadSegments
LoadError LoadElfDay19a(const ElfImage& img, SimAddressSpace& as) {
  if (img.bytes.size() < sizeof(Elf64Ehdr)) {
    return LoadError::kInvalidFormat;
  }
  Elf64Ehdr eh{};
  std::memcpy(&eh, img.bytes.data(), sizeof(eh));
  if (eh.e_type != kEtExec) {
    return LoadError::kInvalidFormat;
  }
  const uint64_t addr_first = GetFirstLoadAddress(img);
  if (addr_first < kAppImageBase) {
    return LoadError::kInvalidFormat;
  }
  for (uint16_t i = 0; i < eh.e_phnum; ++i) {
    Elf64Phdr ph{};
    std::memcpy(&ph, img.bytes.data() + eh.e_phoff + i * sizeof(Elf64Phdr), sizeof(ph));
    if (ph.p_type != kPtLoad) continue;
    const uint64_t num_4k = NumPagesDay19a(ph.p_memsz);
    if (auto err = as.SetupPageMaps(ph.p_vaddr, num_4k); err != LoadError::kSuccess) {
      return err;
    }
    const uint8_t* src = img.bytes.data() + ph.p_offset;
    if (!as.WriteBytes(ph.p_vaddr, src, static_cast<size_t>(ph.p_filesz))) {
      return LoadError::kBadFileBounds;
    }
    as.total_copied_bytes += static_cast<size_t>(ph.p_filesz);
    if (ph.p_memsz > ph.p_filesz) {
      const size_t bss = static_cast<size_t>(ph.p_memsz - ph.p_filesz);
      if (!as.WriteBytes(ph.p_vaddr + ph.p_filesz, nullptr, bss)) {
        return LoadError::kBadFileBounds;
      }
      as.total_zeroed_bytes += bss;
    }
  }
  return LoadError::kSuccess;
}

// Strict ELF loader fixing Audits L1-L5 (with rollback on partial failure)
LoadError LoadElfStrict(const ElfImage& img, SimAddressSpace& as) {
  if (img.bytes.size() < sizeof(Elf64Ehdr)) {
    return LoadError::kInvalidFormat;
  }
  Elf64Ehdr eh{};
  std::memcpy(&eh, img.bytes.data(), sizeof(eh));
  if (std::memcmp(eh.e_ident, "\x7f" "ELF", 4) != 0 || eh.e_type != kEtExec) {
    return LoadError::kInvalidFormat;
  }
  if (eh.e_phentsize != sizeof(Elf64Phdr)) {
    return LoadError::kBadPhdrBounds;
  }
  const uint64_t ph_table_bytes = static_cast<uint64_t>(eh.e_phnum) * eh.e_phentsize;
  if (eh.e_phoff > img.bytes.size() || ph_table_bytes > img.bytes.size() - eh.e_phoff) {
    return LoadError::kBadPhdrBounds;
  }

  std::vector<Elf64Phdr> loads;
  for (uint16_t i = 0; i < eh.e_phnum; ++i) {
    Elf64Phdr ph{};
    std::memcpy(&ph, img.bytes.data() + eh.e_phoff + i * sizeof(Elf64Phdr), sizeof(ph));
    if (ph.p_type != kPtLoad) continue;
    if (ph.p_memsz < ph.p_filesz) {
      return LoadError::kInvalidMemSize;
    }
    if (ph.p_offset > img.bytes.size() || ph.p_filesz > img.bytes.size() - ph.p_offset) {
      return LoadError::kBadFileBounds;
    }
    if (ph.p_memsz > 0) {
      if (ph.p_vaddr > kCanonicalHigherEnd - (ph.p_memsz - 1ULL)) {
        return LoadError::kOverflow;
      }
      const uint64_t seg_end = ph.p_vaddr + ph.p_memsz - 1ULL;
      if (!IsCanonicalHigherHalf(ph.p_vaddr) || !IsCanonicalHigherHalf(seg_end)) {
        return LoadError::kNonHigherHalfSegment;
      }
    }
    loads.push_back(ph);
  }
  if (loads.empty()) {
    return LoadError::kNoLoadSegment;
  }

  std::vector<uint64_t> newly_allocated_pages;
  for (const auto& ph : loads) {
    const uint64_t num_4k = NumPagesExact(ph.p_vaddr, ph.p_memsz);
    const uint64_t base_page = ph.p_vaddr & ~kPageMask4K;
    for (uint64_t j = 0; j < num_4k; ++j) {
      const uint64_t va = base_page + j * kPageSize4K;
      const bool existed = (as.pages.find(va) != as.pages.end());
      if (auto err = as.SetupPageMaps(va, 1); err != LoadError::kSuccess) {
        as.FreePages(newly_allocated_pages);  // Rollback partial allocation (Audit L5)
        return err;
      }
      if (!existed) {
        newly_allocated_pages.push_back(va);
      }
    }
    const uint8_t* src = img.bytes.data() + ph.p_offset;
    const bool ok_copy = as.WriteBytes(ph.p_vaddr, src, static_cast<size_t>(ph.p_filesz));
    assert(ok_copy);
    as.total_copied_bytes += static_cast<size_t>(ph.p_filesz);
    if (ph.p_memsz > ph.p_filesz) {
      const size_t bss = static_cast<size_t>(ph.p_memsz - ph.p_filesz);
      const bool ok_zero = as.WriteBytes(ph.p_vaddr + ph.p_filesz, nullptr, bss);
      assert(ok_zero);
      as.total_zeroed_bytes += bss;
    }
  }
  return LoadError::kSuccess;
}

}  // namespace ch19_elf_load

int main() {
  using namespace ch19_elf_load;

  // 1. Page count math: aligned vs unaligned p_vaddr (Audit L1)
  static_assert(NumPagesDay19a(4096) == 1);
  static_assert(NumPagesExact(kAppImageBase, 4096) == 1);
  static_assert(NumPagesExactSpan(kAppImageBase, 4096) == 1);
  static_assert(NumPagesDay19a(3ULL * 1024 * 1024) == 768);
  static_assert(NumPagesExact(kAppImageBase, 3ULL * 1024 * 1024) == 768);

  // Unaligned p_vaddr = +0x800, p_memsz = 0x1000 spans TWO 4 KiB pages!
  static_assert(NumPagesDay19a(0x1000) == 1);
  static_assert(NumPagesExact(kAppImageBase + 0x800ULL, 0x1000ULL) == 2);
  static_assert(NumPagesExactSpan(kAppImageBase + 0x800ULL, 0x1000ULL) == 2);

  // 2. Bulk CalcLoadAddressRange (4702a59) vs per-segment CopyLoadSegments (day19a)
  const std::vector<Elf64Phdr> gapped = {
      {kPtLoad, kPfR | kPfX, 0x1000, kAppImageBase, 0, 8192, 8192, 0x1000},
      {kPtLoad, kPfR | kPfW, 0x3000, kAppImageBase + 0x0020'0000ULL, 0, 1024, 4096, 0x1000},
  };
  const auto cmp_gap = CompareBulkVsPerSegment(gapped);
  assert(cmp_gap.pages_bulk == 513);
  assert(cmp_gap.pages_per_segment == 3);

  // 3. Successful multi-segment ELF load + .bss zero-clear verification
  std::vector<uint8_t> text_seg(512, 0x90);  // NOP sled
  std::vector<uint8_t> data_seg(256, 0x5A);
  const std::vector<Elf64Phdr> ok_phdrs = {
      {kPtNote, kPfR, 0x100, 0, 0, 32, 32, 4},
      {kPtLoad, kPfR | kPfX, 0x1000, kAppImageBase, 0, 512, 512, 0x1000},
      {kPtLoad, kPfR | kPfW, 0x1200, kAppImageBase + 0x1000, 0, 256, 4096, 0x1000},  // 3840 B .bss
  };
  const auto ok_img = BuildSyntheticElf(kEtExec, kAppImageBase, ok_phdrs,
                                        {std::vector<uint8_t>(32, 0xCC), text_seg, data_seg});
  SimAddressSpace as_ok;
  assert(LoadElfStrict(ok_img, as_ok) == LoadError::kSuccess);
  assert(as_ok.allocated_frames == 2);
  assert(as_ok.ReadByte(kAppImageBase) == 0x90);
  assert(as_ok.ReadByte(kAppImageBase + 0x1000) == 0x5A);
  assert(as_ok.ReadByte(kAppImageBase + 0x1100) == 0x00);  // .bss cleared (not 0xAA poison)
  assert(as_ok.ReadByte(kAppImageBase + 0x1FFF) == 0x00);
  assert(as_ok.total_copied_bytes == 768 && as_ok.total_zeroed_bytes == 3840);

  // 4. Audit L1 reproduction: unaligned p_vaddr triggers page fault in day19a, succeeds in strict
  const std::vector<Elf64Phdr> unaligned_phdr = {
      {kPtLoad, kPfR | kPfW, 0x1000, kAppImageBase + 0x800, 0, 0x1000, 0x1000, 0x1000},
  };
  const auto unaligned_img = BuildSyntheticElf(kEtExec, kAppImageBase + 0x800, unaligned_phdr,
                                               {std::vector<uint8_t>(0x1000, 0x42)});
  SimAddressSpace as_bug;
  assert(LoadElfDay19a(unaligned_img, as_bug) == LoadError::kBadFileBounds);
  assert(as_bug.page_faults == 1);
  SimAddressSpace as_fix;
  assert(LoadElfStrict(unaligned_img, as_fix) == LoadError::kSuccess);
  assert(as_fix.allocated_frames == 2 && as_fix.page_faults == 0);

  // 5. Same-page sharing across two PT_LOAD segments (idempotent reuse)
  const std::vector<Elf64Phdr> shared_phdr = {
      {kPtLoad, kPfR | kPfX, 0x1000, kAppImageBase, 0, 256, 256, 0x1000},
      {kPtLoad, kPfR | kPfW, 0x1100, kAppImageBase + 0x200, 0, 256, 256, 0x1000},
  };
  const auto shared_img = BuildSyntheticElf(kEtExec, kAppImageBase, shared_phdr,
                                            {std::vector<uint8_t>(256, 0x11), std::vector<uint8_t>(256, 0x22)});
  SimAddressSpace as_shared;
  assert(LoadElfStrict(shared_img, as_shared) == LoadError::kSuccess);
  assert(as_shared.allocated_frames == 1 && as_shared.map_reuse_hits == 1);

  // 6. Audits L2, L3, L4, L5
  // L2: p_memsz < p_filesz
  const auto l2_img = BuildSyntheticElf(
      kEtExec, kAppImageBase,
      {{kPtLoad, kPfR, 0x1000, kAppImageBase, 0, 512, 256, 0x1000}},
      {std::vector<uint8_t>(512, 0)});
  SimAddressSpace as_l2;
  assert(LoadElfStrict(l2_img, as_l2) == LoadError::kInvalidMemSize);

  // L3: p_offset + p_filesz > file_size
  ElfImage l3_img = ok_img;
  Elf64Phdr bad_ph{};
  std::memcpy(&bad_ph, l3_img.bytes.data() + sizeof(Elf64Ehdr) + sizeof(Elf64Phdr), sizeof(bad_ph));
  bad_ph.p_filesz = 0x10000;
  bad_ph.p_memsz = 0x10000;
  std::memcpy(l3_img.bytes.data() + sizeof(Elf64Ehdr) + sizeof(Elf64Phdr), &bad_ph, sizeof(bad_ph));
  SimAddressSpace as_l3;
  assert(LoadElfStrict(l3_img, as_l3) == LoadError::kBadFileBounds);

  // L4: ET_DYN rejected, no PT_LOAD rejected, 2nd PT_LOAD lower-half rejected
  const auto et_dyn_img = BuildSyntheticElf(kEtDyn, kAppImageBase, ok_phdrs,
                                            {std::vector<uint8_t>(32, 0), text_seg, data_seg});
  SimAddressSpace as_dyn;
  assert(LoadElfStrict(et_dyn_img, as_dyn) == LoadError::kInvalidFormat);

  const auto no_load_img = BuildSyntheticElf(kEtExec, kAppImageBase,
                                             {{kPtNote, kPfR, 0x100, 0, 0, 16, 16, 4}},
                                             {std::vector<uint8_t>(16, 0)});
  SimAddressSpace as_nol;
  assert(LoadElfStrict(no_load_img, as_nol) == LoadError::kNoLoadSegment);

  const auto bypass_img = BuildSyntheticElf(
      kEtExec, kAppImageBase,
      {
          {kPtLoad, kPfR | kPfX, 0x1000, kAppImageBase, 0, 256, 256, 0x1000},
          {kPtLoad, kPfR | kPfW, 0x1100, 0x0010'0000ULL, 0, 256, 256, 0x1000},
      },
      {std::vector<uint8_t>(256, 0), std::vector<uint8_t>(256, 0)});
  SimAddressSpace as_bypass;
  assert(LoadElfStrict(bypass_img, as_bypass) == LoadError::kNonHigherHalfSegment);

  // L5: Partial failure rollback leaves 0 leaked frames (vs day19a leaking seg 0)
  const auto oom_img = BuildSyntheticElf(
      kEtExec, kAppImageBase,
      {
          {kPtLoad, kPfR | kPfX, 0x1000, kAppImageBase, 0, 256, 4096, 0x1000},
          {kPtLoad, kPfR | kPfW, 0x2000, kAppImageBase + 0x10000, 0, 256, 4096 * 4, 0x1000},
      },
      {std::vector<uint8_t>(256, 1), std::vector<uint8_t>(256, 2)});
  SimAddressSpace as_oom_bug;
  as_oom_bug.max_frames = 3;
  assert(LoadElfDay19a(oom_img, as_oom_bug) == LoadError::kFrameTooSmall);
  assert(as_oom_bug.allocated_frames == 3);  // Leaked 3 frames!

  SimAddressSpace as_oom_fix;
  as_oom_fix.max_frames = 3;
  assert(LoadElfStrict(oom_img, as_oom_fix) == LoadError::kFrameTooSmall);
  assert(as_oom_fix.allocated_frames == 0);  // Clean rollback!

  std::cout << "[ch19_elf_load] ALL CHECKS PASSED\n"
            << "  Aligned 3 MiB   : day19a=" << NumPagesDay19a(3ULL * 1024 * 1024)
            << " exact=" << NumPagesExact(kAppImageBase, 3ULL * 1024 * 1024) << " pages\n"
            << "  Unaligned +0x800: day19a=" << NumPagesDay19a(0x1000)
            << " (page_faults=" << as_bug.page_faults << ") vs exact="
            << NumPagesExact(kAppImageBase + 0x800, 0x1000) << " pages\n"
            << "  2 MiB gap saves : bulk=" << cmp_gap.pages_bulk
            << " vs per-seg=" << cmp_gap.pages_per_segment
            << " (" << (cmp_gap.pages_bulk / cmp_gap.pages_per_segment) << "x reduction)\n"
            << "  .bss zero-clear : copied=" << as_ok.total_copied_bytes
            << " B, zeroed=" << as_ok.total_zeroed_bytes << " B\n"
            << "  OOM rollback    : day19a_leaked=" << as_oom_bug.allocated_frames
            << " frames vs strict_leaked=" << as_oom_fix.allocated_frames << " frames\n";
  return 0;
}
