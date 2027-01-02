#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace ch17_ls {

// Exact mirror of MikanOS osbook_day17b: kernel/fat.hpp
namespace fat {

struct BPB {
  uint8_t jump_boot[3];
  char oem_name[8];
  uint16_t bytes_per_sector;
  uint8_t sectors_per_cluster;
  uint16_t reserved_sector_count;
  uint8_t num_fats;
  uint16_t root_entry_count;
  uint16_t total_sectors_16;
  uint8_t media;
  uint16_t fat_size_16;
  uint16_t sectors_per_track;
  uint16_t num_heads;
  uint32_t hidden_sectors;
  uint32_t total_sectors_32;
  uint32_t fat_size_32;
  uint16_t ext_flags;
  uint16_t fs_version;
  uint32_t root_cluster;
  uint16_t fs_info;
  uint16_t backup_boot_sector;
  uint8_t reserved[12];
  uint8_t drive_number;
  uint8_t reserved1;
  uint8_t boot_signature;
  uint32_t volume_id;
  char volume_label[11];
  char fs_type[8];
} __attribute__((packed));

enum class Attribute : uint8_t {
  kReadOnly  = 0x01,
  kHidden    = 0x02,
  kSystem    = 0x04,
  kVolumeID  = 0x08,
  kDirectory = 0x10,
  kArchive   = 0x20,
  kLongName  = 0x0f,
};

struct DirectoryEntry {
  unsigned char name[11];
  Attribute attr;
  uint8_t ntres;
  uint8_t create_time_tenth;
  uint16_t create_time;
  uint16_t create_date;
  uint16_t last_access_date;
  uint16_t first_cluster_high;
  uint16_t write_time;
  uint16_t write_date;
  uint16_t first_cluster_low;
  uint32_t file_size;

  uint32_t FirstCluster() const {
    return first_cluster_low |
           (static_cast<uint32_t>(first_cluster_high) << 16);
  }
} __attribute__((packed));

// Host-testable pointer + explicit offset function (mirrors fat.cpp)
inline BPB* boot_volume_image = nullptr;

inline void Initialize(void* volume_image) {
  boot_volume_image = reinterpret_cast<BPB*>(volume_image);
}

inline uint64_t ComputeClusterSector(const BPB& bpb, unsigned long cluster) {
  return static_cast<uint64_t>(bpb.reserved_sector_count) +
         static_cast<uint64_t>(bpb.num_fats) * bpb.fat_size_32 +
         (cluster - 2UL) * bpb.sectors_per_cluster;
}

inline uint64_t ComputeClusterByteOffset(const BPB& bpb, unsigned long cluster) {
  return ComputeClusterSector(bpb, cluster) * bpb.bytes_per_sector;
}

inline uintptr_t GetClusterAddr(unsigned long cluster) {
  unsigned long sector_num =
      boot_volume_image->reserved_sector_count +
      static_cast<unsigned long>(boot_volume_image->num_fats) *
          boot_volume_image->fat_size_32 +
      (cluster - 2UL) * boot_volume_image->sectors_per_cluster;
  uintptr_t offset = static_cast<uintptr_t>(sector_num) *
                     boot_volume_image->bytes_per_sector;
  return reinterpret_cast<uintptr_t>(boot_volume_image) + offset;
}

template <class T>
T* GetSectorByCluster(unsigned long cluster) {
  return reinterpret_cast<T*>(GetClusterAddr(cluster));
}

inline void ReadName(const DirectoryEntry& entry, char* base, char* ext) {
  std::memcpy(base, &entry.name[0], 8);
  base[8] = 0;
  for (int i = 7; i >= 0 && base[i] == 0x20; --i) {
    base[i] = 0;
  }

  std::memcpy(ext, &entry.name[8], 3);
  ext[3] = 0;
  for (int i = 2; i >= 0 && ext[i] == 0x20; --i) {
    ext[i] = 0;
  }
}

}  // namespace fat

// Compile-time invariants matching osbook_day17b
static_assert(sizeof(fat::BPB) == 90);
static_assert(alignof(fat::BPB) == 1);
static_assert(offsetof(fat::BPB, bytes_per_sector) == 11);
static_assert(offsetof(fat::BPB, sectors_per_cluster) == 13);
static_assert(offsetof(fat::BPB, reserved_sector_count) == 14);
static_assert(offsetof(fat::BPB, num_fats) == 16);
static_assert(offsetof(fat::BPB, fat_size_32) == 36);
static_assert(offsetof(fat::BPB, root_cluster) == 44);
static_assert(sizeof(fat::Attribute) == 1);
static_assert(sizeof(fat::DirectoryEntry) == 32);
static_assert(alignof(fat::DirectoryEntry) == 1);
static_assert(offsetof(fat::DirectoryEntry, name) == 0);
static_assert(offsetof(fat::DirectoryEntry, attr) == 11);
static_assert(offsetof(fat::DirectoryEntry, first_cluster_high) == 20);
static_assert(offsetof(fat::DirectoryEntry, first_cluster_low) == 26);
static_assert(offsetof(fat::DirectoryEntry, file_size) == 28);
static_assert(static_cast<uint8_t>(fat::Attribute::kLongName) ==
              (static_cast<uint8_t>(fat::Attribute::kReadOnly) |
               static_cast<uint8_t>(fat::Attribute::kHidden) |
               static_cast<uint8_t>(fat::Attribute::kSystem) |
               static_cast<uint8_t>(fat::Attribute::kVolumeID)));
// Worst-case SFN formatted output: "12345678.123\n\0" = 14 B <= char s[64]
static_assert(8 + 1 + 3 + 1 + 1 == 14);
static_assert(14 < 64);

fat::DirectoryEntry MakeEntry(const char raw_name11[11], fat::Attribute attr,
                              uint32_t first_cluster, uint32_t file_size) {
  fat::DirectoryEntry e{};
  std::memcpy(e.name, raw_name11, 11);
  e.attr = attr;
  e.first_cluster_high = static_cast<uint16_t>((first_cluster >> 16) & 0xFFFFu);
  e.first_cluster_low = static_cast<uint16_t>(first_cluster & 0xFFFFu);
  e.file_size = file_size;
  return e;
}

fat::DirectoryEntry MakeLfnEntry(uint8_t ord, uint8_t checksum) {
  fat::DirectoryEntry e{};
  std::memset(&e, 0, sizeof(e));
  e.name[0] = ord;
  e.attr = fat::Attribute::kLongName;
  e.create_time_tenth = checksum;
  return e;
}

struct LsOptions {
  bool buggy_signed_e5 = false;
  bool filter_volume_id = false;
  bool mark_directory = false;
  bool decode_0x05 = false;
};

struct LsResult {
  std::vector<std::string> lines;
  int scanned = 0;
  int skipped_deleted = 0;
  int skipped_lfn = 0;
  int skipped_volume_id = 0;
  bool hit_end_marker = false;
};

// Deliberately reproduces L4 (signed char promotion vs 0xe5) without warning pragmas.
inline bool BuggySignedE5Match(signed char ch, int marker = 0xe5) {
  return static_cast<int>(ch) == marker;
}

// Mirrors Terminal::ExecuteLine() "ls" branch in osbook_day17b:kernel/terminal.cpp:135-159
LsResult RunLsOnCurrentVolume(const LsOptions& opt = {}) {
  LsResult result;
  auto* root_dir_entries = fat::GetSectorByCluster<fat::DirectoryEntry>(
      fat::boot_volume_image->root_cluster);
  const std::size_t entries_per_cluster =
      fat::boot_volume_image->bytes_per_sector / sizeof(fat::DirectoryEntry) *
      fat::boot_volume_image->sectors_per_cluster;

  char base[9], ext[4];
  char s[64];
  for (std::size_t i = 0; i < entries_per_cluster; ++i) {
    ++result.scanned;
    // Note: unqualified ReadName(...) resolves to fat::ReadName via C++ ADL!
    ReadName(root_dir_entries[i], base, ext);
    if (base[0] == 0x00) {
      result.hit_end_marker = true;
      break;
    } else if (!opt.buggy_signed_e5 && static_cast<uint8_t>(base[0]) == 0xe5) {
      ++result.skipped_deleted;
      continue;
    } else if (opt.buggy_signed_e5 &&
               BuggySignedE5Match(static_cast<signed char>(base[0]))) {
      ++result.skipped_deleted;
      continue;
    } else if (root_dir_entries[i].attr == fat::Attribute::kLongName) {
      ++result.skipped_lfn;
      continue;
    } else if (opt.filter_volume_id &&
               root_dir_entries[i].attr == fat::Attribute::kVolumeID) {
      ++result.skipped_volume_id;
      continue;
    }

    if (opt.decode_0x05 && static_cast<uint8_t>(base[0]) == 0x05) {
      base[0] = static_cast<char>(0xe5);
    }

    if (ext[0]) {
      std::snprintf(s, sizeof(s), "%s.%s\n", base, ext);
    } else if (opt.mark_directory &&
               root_dir_entries[i].attr == fat::Attribute::kDirectory) {
      std::snprintf(s, sizeof(s), "%s/\n", base);
    } else {
      std::snprintf(s, sizeof(s), "%s\n", base);
    }
    result.lines.emplace_back(s);
  }
  return result;
}

// Compute MikanTerm scroll count (60x15, prompt row takes 1 row before Enter)
int ComputeMikanTermScrolls(std::size_t output_lines, int rows = 15) {
  // Start after `>ls\n` at y=1, print `output_lines` lines, then print `>` prompt
  int cursor_y = 1;
  int scrolls = 0;
  for (std::size_t i = 0; i < output_lines; ++i) {
    if (cursor_y < rows - 1) {
      ++cursor_y;
    } else {
      ++scrolls;
    }
  }
  return scrolls;
}

void RunAllTests() {
  // --- Test 1: Realistic MikanOS Ch17.2 BPB math (without allocating 200 MiB) ---
  fat::BPB real_bpb{};
  real_bpb.bytes_per_sector = 512;
  real_bpb.sectors_per_cluster = 2;
  real_bpb.reserved_sector_count = 32;
  real_bpb.num_fats = 2;
  real_bpb.fat_size_32 = 1588;
  real_bpb.root_cluster = 2;

  assert(fat::ComputeClusterSector(real_bpb, 2) == 3208);
  assert(fat::ComputeClusterByteOffset(real_bpb, 2) == 0x191000ULL);
  assert(fat::ComputeClusterSector(real_bpb, 3) == 3210);
  assert(fat::ComputeClusterByteOffset(real_bpb, 3) == 0x191400ULL);
  assert(fat::ComputeClusterSector(real_bpb, 5) == 3214);
  assert(fat::ComputeClusterByteOffset(real_bpb, 5) == 0x191C00ULL);
  assert(fat::ComputeClusterSector(real_bpb, 100) == 3404);
  assert(fat::ComputeClusterByteOffset(real_bpb, 100) == 0x1A9800ULL);

  // L1 fault check: cluster < 2 underflows unsigned long!
  const unsigned long underflow_c0 = 0UL - 2UL;
  const unsigned long underflow_c1 = 1UL - 2UL;
  assert(underflow_c0 == std::numeric_limits<unsigned long>::max() - 1UL);
  assert(underflow_c1 == std::numeric_limits<unsigned long>::max());

  // --- Test 2: Compact in-memory FAT32 volume for ASan-safe root dir scan ---
  // reserved=1, num_fats=1, fat_size_32=1, spc=2, bps=512 => cluster #2 at sector 2 (offset 1024)
  // Cluster #2 holds 32 entries (1024 B).
  constexpr uint16_t kBps = 512;
  constexpr uint8_t kSpc = 2;
  constexpr uint16_t kRsv = 1;
  constexpr uint8_t kNumFats = 1;
  constexpr uint32_t kFatSz = 1;
  constexpr std::size_t kDataStart = (kRsv + kNumFats * kFatSz) * kBps;  // 1024
  constexpr std::size_t kClusterBytes = kBps * kSpc;                     // 1024
  std::vector<uint8_t> vol(kDataStart + kClusterBytes * 2, 0);

  fat::BPB bpb{};
  bpb.jump_boot[0] = 0xEB;
  bpb.jump_boot[1] = 0x58;
  bpb.jump_boot[2] = 0x90;
  std::memcpy(bpb.oem_name, "mkfs.fat", 8);
  bpb.bytes_per_sector = kBps;
  bpb.sectors_per_cluster = kSpc;
  bpb.reserved_sector_count = kRsv;
  bpb.num_fats = kNumFats;
  bpb.fat_size_32 = kFatSz;
  bpb.root_cluster = 2;
  std::memcpy(bpb.volume_label, "MIKAN OS   ", 11);
  std::memcpy(bpb.fs_type, "FAT32   ", 8);
  std::memcpy(vol.data(), &bpb, sizeof(bpb));

  fat::Initialize(vol.data());
  assert(fat::boot_volume_image == reinterpret_cast<fat::BPB*>(vol.data()));

  // Verify templatized GetSectorByCluster<T> returns exact typed pointers
  auto* entries = fat::GetSectorByCluster<fat::DirectoryEntry>(2);
  auto* raw_ptr = fat::GetSectorByCluster<uint8_t>(2);
  assert(reinterpret_cast<uintptr_t>(entries) ==
         reinterpret_cast<uintptr_t>(vol.data()) + kDataStart);
  assert(reinterpret_cast<uintptr_t>(raw_ptr) ==
         reinterpret_cast<uintptr_t>(entries));

  // Populate root directory cluster #2
  entries[0] = MakeEntry("MIKAN OS   ", fat::Attribute::kVolumeID, 0, 0);
  entries[1] = MakeEntry("\xE5" "LDFILE TXT", fat::Attribute::kArchive, 12, 512);
  entries[2] = MakeLfnEntry(0x42, 0x1B);
  entries[3] = MakeLfnEntry(0x01, 0x1B);
  entries[4] = MakeEntry("HELLOW~1TXT", fat::Attribute::kArchive, 14, 128);
  entries[5] = MakeEntry("KERNEL  ELF", fat::Attribute::kArchive, 5, 294912);
  entries[6] = MakeEntry("EFI        ", fat::Attribute::kDirectory, 3, 0);
  entries[7] = MakeEntry("APPS       ", fat::Attribute::kDirectory, 10, 0);
  entries[8] = MakeEntry("MAKEFILE   ", fat::Attribute::kArchive, 22, 1024);
  entries[9] = MakeEntry("README  TXT", fat::Attribute::kArchive, 25, 2048);
  entries[10] = MakeEntry("RPN        ", fat::Attribute::kArchive, 30, 8192);
  // 11..31 remain 0x00 (end marker at index 11)

  // Verify FirstCluster() helper (defined in fat.hpp, ready for Ch 18)
  entries[5].first_cluster_high = 0x0001;
  entries[5].first_cluster_low = 0x0005;
  assert(entries[5].FirstCluster() == 0x00010005u);
  entries[5].first_cluster_high = 0x0000;
  entries[5].first_cluster_low = 0x0005;
  assert(entries[5].FirstCluster() == 5u);

  // Exact day17b ls run
  const LsResult day17b_res = RunLsOnCurrentVolume();
  assert(day17b_res.hit_end_marker);
  assert(day17b_res.scanned == 12);
  assert(day17b_res.skipped_deleted == 1);
  assert(day17b_res.skipped_lfn == 2);
  const std::vector<std::string> expected_day17b = {
      "MIKAN OS\n",
      "HELLOW~1.TXT\n",
      "KERNEL.ELF\n",
      "EFI\n",
      "APPS\n",
      "MAKEFILE\n",
      "README.TXT\n",
      "RPN\n",
  };
  assert(day17b_res.lines == expected_day17b);

  // L2: Enhanced filter (skip kVolumeID + mark directory with '/')
  LsOptions opt_clean{};
  opt_clean.filter_volume_id = true;
  opt_clean.mark_directory = true;
  const LsResult clean_res = RunLsOnCurrentVolume(opt_clean);
  assert(clean_res.skipped_volume_id == 1);
  assert(clean_res.lines.size() == 7);
  assert(clean_res.lines[0] == "HELLOW~1.TXT\n");
  assert(clean_res.lines[2] == "EFI/\n");
  assert(clean_res.lines[3] == "APPS/\n");

  // L4: Signed char 0xE5 bug leaks deleted entry!
  LsOptions opt_signed_bug{};
  opt_signed_bug.buggy_signed_e5 = true;
  const LsResult buggy_res = RunLsOnCurrentVolume(opt_signed_bug);
  assert(buggy_res.skipped_deleted == 0);
  assert(buggy_res.lines.size() == expected_day17b.size() + 1);
  assert(static_cast<uint8_t>(buggy_res.lines[1][0]) == 0xE5);

  // L3: Single-cluster truncation (fill all 32 slots in cluster #2 + 4 in cluster #3)
  std::vector<uint8_t> vol_full(kDataStart + kClusterBytes * 2, 0);
  std::memcpy(vol_full.data(), &bpb, sizeof(bpb));
  fat::Initialize(vol_full.data());
  auto* c2 = fat::GetSectorByCluster<fat::DirectoryEntry>(2);
  auto* c3 = fat::GetSectorByCluster<fat::DirectoryEntry>(3);
  char namebuf[12];
  for (int i = 0; i < 32; ++i) {
    std::snprintf(namebuf, sizeof(namebuf), "FILE%02d  TXT", i);
    c2[i] = MakeEntry(namebuf, fat::Attribute::kArchive, static_cast<uint32_t>(100 + i), 64);
  }
  for (int i = 0; i < 4; ++i) {
    std::snprintf(namebuf, sizeof(namebuf), "OVER%02d  TXT", i);
    c3[i] = MakeEntry(namebuf, fat::Attribute::kArchive, static_cast<uint32_t>(200 + i), 64);
  }
  const LsResult full_res = RunLsOnCurrentVolume();
  assert(!full_res.hit_end_marker);
  assert(full_res.scanned == 32);
  assert(full_res.lines.size() == 32);
  assert(full_res.lines.back() == "FILE31.TXT\n");
  // Cluster #3 holds 4 unreachable entries until Ch 18.1 NextCluster!
  char base[9], ext[4];
  fat::ReadName(c3[0], base, ext);
  assert(std::string(base) == "OVER00" && std::string(ext) == "TXT");

  // MikanTerm scroll checks
  assert(ComputeMikanTermScrolls(8) == 0);
  assert(ComputeMikanTermScrolls(13) == 0);
  assert(ComputeMikanTermScrolls(14) == 1);
  assert(ComputeMikanTermScrolls(32) == 19);

  // Restore demo volume and print concise report
  std::cout << "=== Chapter 17.5 ls Command Verification (osbook_day17b) ===\n";
  std::cout << "[OK] Struct layout: sizeof(BPB)=" << sizeof(fat::BPB)
            << ", sizeof(DirectoryEntry)=" << sizeof(fat::DirectoryEntry)
            << ", alignof=" << alignof(fat::DirectoryEntry) << "\n";
  std::cout << "[OK] MikanOS FAT32 cluster offsets (bps=512, spc=2, rsv=32, fats=2, fatsz=1588):\n";
  for (unsigned long c : {2UL, 3UL, 5UL, 100UL}) {
    std::cout << "     cluster #" << std::setw(3) << c
              << " -> sector " << fat::ComputeClusterSector(real_bpb, c)
              << " (offset 0x" << std::hex << std::uppercase
              << fat::ComputeClusterByteOffset(real_bpb, c)
              << std::dec << ")\n";
  }
  std::cout << "[OK] day17b ls output (" << day17b_res.lines.size()
            << " lines, scanned=" << day17b_res.scanned
            << ", skipped_del=" << day17b_res.skipped_deleted
            << ", skipped_lfn=" << day17b_res.skipped_lfn << "):\n";
  for (const auto& line : day17b_res.lines) {
    std::cout << "     " << line;
  }
  std::cout << "[OK] L1 unsigned underflow: cluster=0 -> 0x" << std::hex
            << underflow_c0 << ", cluster=1 -> 0x" << underflow_c1 << std::dec << "\n";
  std::cout << "[OK] L2 kVolumeID filter + dir '/': " << clean_res.lines.size()
            << " entries (MIKAN OS hidden, EFI/ & APPS/ marked)\n";
  std::cout << "[OK] L3 single-cluster cap: scanned=" << full_res.scanned
            << "/36 (4 entries in cluster #3 unreachable until Ch 18.1)\n";
  std::cout << "[OK] L4 signed char 0xE5 bug: leaked "
            << (buggy_res.lines.size() - day17b_res.lines.size())
            << " deleted entry\n";
  std::cout << "[OK] L6 worst-case SFN line=14 B <= s[64] (headroom=50 B); ADL ReadName verified\n";
  std::cout << "[OK] MikanTerm scrolls: 8 lines->" << ComputeMikanTermScrolls(8)
            << ", 14 lines->" << ComputeMikanTermScrolls(14)
            << ", 32 lines->" << ComputeMikanTermScrolls(32) << "\n";
  std::cout << "ALL CHAPTER 17.5 CHECKS PASSED.\n";
}

}  // namespace ch17_ls

int main() {
  ch17_ls::RunAllTests();
  return 0;
}
