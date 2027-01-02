// Chapter 17 Comprehensive Exercises: File Systems & FAT32 (17.1-17.5 + Column 17.1)
// Scope: 17.1 (theory), 17.2 (BPB), 17.3 (DirectoryEntry),
//        17.4 (osbook_day17a), 17.5 (osbook_day17b)
//
// Compile & verify (zero warnings, ASan + UBSan):
//   g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined
//       src/ch17/os_chapter17_exercises.cpp -o build/bin/ch17_os_chapter17_exercises_asan

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace mikan_ch17_ex {

namespace fat {

struct BPBPacked {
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

struct BPBUnpacked {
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
};

static_assert(sizeof(BPBPacked) == 90);
static_assert(sizeof(BPBUnpacked) == 96);
static_assert(offsetof(BPBPacked, bytes_per_sector) == 11);
static_assert(offsetof(BPBUnpacked, bytes_per_sector) == 12);
static_assert(offsetof(BPBPacked, fat_size_32) == 36);
static_assert(offsetof(BPBUnpacked, fat_size_32) == 40);
static_assert(offsetof(BPBPacked, volume_id) == 67);
static_assert(offsetof(BPBUnpacked, volume_id) == 72);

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

struct DirectoryEntryUnpacked {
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
};

static_assert(sizeof(DirectoryEntry) == 32);
static_assert(alignof(DirectoryEntry) == 1);
static_assert(sizeof(DirectoryEntryUnpacked) == 32);
static_assert(alignof(DirectoryEntryUnpacked) == 4);

constexpr uint32_t kFat32Mask = 0x0FFFFFFFu;
constexpr uint32_t kFat32EocMin = 0x0FFFFFF8u;
constexpr uint32_t kFat32Bad = 0x0FFFFFF7u;
constexpr uint64_t kCapBytes16MiB = 16ull * 1024ull * 1024ull;

constexpr uint16_t ReadLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

constexpr uint32_t ReadLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

uint8_t LfnChecksum(const char sfn11[11]) {
  uint8_t sum = 0;
  for (int i = 0; i < 11; ++i) {
    sum = static_cast<uint8_t>(((sum & 1u) ? 0x80u : 0x00u) + (sum >> 1u) +
                               static_cast<uint8_t>(sfn11[i]));
  }
  return sum;
}

void ReadName(const DirectoryEntry& entry, char base[9], char ext[4]) {
  std::memcpy(base, &entry.name[0], 8);
  base[8] = '\0';
  for (int i = 7; i >= 0 && base[i] == 0x20; --i) {
    base[i] = '\0';
  }
  std::memcpy(ext, &entry.name[8], 3);
  ext[3] = '\0';
  for (int i = 2; i >= 0 && ext[i] == 0x20; --i) {
    ext[i] = '\0';
  }
}

uint64_t ClusterToSector(uint64_t cluster,
                         uint64_t reserved_sectors,
                         uint64_t num_fats,
                         uint64_t fat_size_32,
                         uint64_t sectors_per_cluster) {
  assert(cluster >= 2);
  return reserved_sectors + num_fats * fat_size_32 + (cluster - 2) * sectors_per_cluster;
}

}  // namespace fat

// ============================================================================
// 17.1: Slack math, fatgen103 thresholds, FAT32 28-bit mask & EOC
// ============================================================================
void VerifySection17_1() {
  constexpr uint64_t num_files = 1000;
  constexpr uint64_t file_size = 100;
  constexpr uint64_t cluster_size = 32768;
  constexpr uint64_t allocated = num_files * cluster_size;
  constexpr uint64_t logical = num_files * file_size;
  constexpr uint64_t slack = allocated - logical;
  static_assert(allocated == 32768000);
  static_assert(slack == 32668000);
  const double eff = static_cast<double>(logical) / static_cast<double>(allocated) * 100.0;
  assert(eff > 0.305 && eff < 0.306);

  auto classify = [](uint32_t clusters) -> std::string {
    if (clusters < 4085) return "FAT12";
    if (clusters < 65525) return "FAT16";
    return "FAT32";
  };
  assert(classify(4084) == "FAT12");
  assert(classify(4085) == "FAT16");
  assert(classify(65524) == "FAT16");
  assert(classify(65525) == "FAT32");

  // Trace FAT32 chain with upper 4 reserved bits set (must mask with 0x0FFFFFFF)
  const std::array<uint32_t, 6> table = {
      0x0FFFFFF8u, 0x0FFFFFFFu, 0xF0000003u, 0xA0000005u, 0x00000000u, 0x1FFFFFFFu,
  };
  std::vector<uint32_t> chain;
  uint32_t cur = 2;
  while (true) {
    chain.push_back(cur);
    const uint32_t next = table[cur] & fat::kFat32Mask;
    assert(next != fat::kFat32Bad);
    if (next >= fat::kFat32EocMin) break;
    cur = next;
  }
  assert((chain == std::vector<uint32_t>{2, 3, 5}));
  std::cout << "[17.1] OK: slack=32,668,000 B (eff=0.305%), fatgen103 4085/65525, FAT32 28-bit chain {2,3,5}\n";
}

// ============================================================================
// 17.2: 90 B BPB packed vs 96 B unpacked & MikanOS FAT32 region boundaries
// ============================================================================
void VerifySection17_2() {
  constexpr uint64_t bps = 512;
  constexpr uint64_t spc = 2;
  constexpr uint64_t reserved = 32;
  constexpr uint64_t num_fats = 2;
  constexpr uint64_t fat_size_32 = 1588;
  constexpr uint64_t total_sectors = 409600;  // 200 MiB

  constexpr uint64_t fat1_sec = reserved;
  constexpr uint64_t fat2_sec = reserved + fat_size_32;
  constexpr uint64_t first_data_sec = reserved + num_fats * fat_size_32;
  constexpr uint64_t data_sectors = total_sectors - first_data_sec;
  constexpr uint64_t count_of_clusters = data_sectors / spc;

  static_assert(fat1_sec == 32 && fat1_sec * bps == 0x4000);
  static_assert(fat2_sec == 1620 && fat2_sec * bps == 0xCA800);
  static_assert(first_data_sec == 3208 && first_data_sec * bps == 0x191000);
  static_assert(count_of_clusters == 203196);

  // Verify unaligned LE read helper (avoids UB on offset 11 / 67)
  const std::array<uint8_t, 4> le_bytes = {0xB3, 0xED, 0x23, 0x23};
  assert(fat::ReadLe32(le_bytes.data()) == 0x2323EDB3u);
  const std::array<uint8_t, 2> le_bps = {0x00, 0x02};
  assert(fat::ReadLe16(le_bps.data()) == 512u);

  std::cout << "[17.2] OK: BPB 90B packed vs 96B unpacked, FAT1=0x4000, FAT2=0xCA800, Data=0x191000, clusters=203196\n";
}

// ============================================================================
// 17.3: 32 B DirectoryEntry, LFN checksum 0x1B, DOS datetime & split cluster
// ============================================================================
void VerifySection17_3() {
  assert(fat::LfnChecksum("HELLOW~1TXT") == 0x1Bu);

  fat::DirectoryEntry e{};
  std::memcpy(e.name, "BIG     BIN", 11);
  e.attr = fat::Attribute::kArchive;
  e.first_cluster_high = 0x8001u;
  e.first_cluster_low = 0x2345u;
  assert(e.FirstCluster() == 0x80012345u);
  assert((e.FirstCluster() & fat::kFat32Mask) == 0x00012345u);

  // DOS datetime: 2026-12-31 14:25:44 + tenth 150 -> 14:25:45.500
  const uint16_t dos_date = static_cast<uint16_t>(((2026 - 1980) << 9) | (12 << 5) | 31);
  const uint16_t dos_time = static_cast<uint16_t>((14 << 11) | (25 << 5) | (44 / 2));
  const uint8_t tenth = 150;
  const int yr = 1980 + ((dos_date >> 9) & 0x7Fu);
  const int mo = (dos_date >> 5) & 0x0Fu;
  const int dy = dos_date & 0x1Fu;
  const int hr = (dos_time >> 11) & 0x1Fu;
  const int mi = (dos_time >> 5) & 0x3Fu;
  const int sc = (dos_time & 0x1Fu) * 2 + tenth / 100;
  const int ms = (tenth % 100) * 10;
  assert(yr == 2026 && mo == 12 && dy == 31 && hr == 14 && mi == 25 && sc == 45 && ms == 500);

  std::cout << "[17.3] OK: DirEnt 32B (align 1 vs 4), LFN chk=0x1B, FirstCluster=0x80012345, DOS=2026-12-31 14:25:45.500\n";
}

// ============================================================================
// 17.4 + Column 17.1: 16 MiB cap coverage & FAT32 minimum size
// ============================================================================
void VerifySection17_4() {
  constexpr uint64_t first_data_bytes = 3208ull * 512ull;  // 1,642,496 B
  constexpr uint64_t usable_bytes = fat::kCapBytes16MiB - first_data_bytes;
  constexpr uint64_t loaded_clusters = usable_bytes / 1024ull;
  constexpr uint64_t total_clusters = 203196ull;
  static_assert(loaded_clusters == 14780);
  const double cov_pct = static_cast<double>(loaded_clusters) / static_cast<double>(total_clusters) * 100.0;
  assert(cov_pct > 7.27 && cov_pct < 7.28);

  constexpr uint64_t fat32_min_data = 65525ull * 512ull;
  static_assert(fat32_min_data > fat::kCapBytes16MiB);  // ~32.0 MiB > 16 MiB

  // Memory protection check: EfiLoaderData must NOT be marked available
  enum class MemType { kConventional, kBootServicesData, kLoaderData };
  auto is_available = [](MemType t) {
    return t == MemType::kConventional || t == MemType::kBootServicesData;
  };
  assert(!is_available(MemType::kLoaderData));

  std::cout << "[17.4] OK: 16MiB cap covers 14,780/203,196 ("
            << std::fixed << std::setprecision(3) << cov_pct
            << "%), FAT32 min data=" << fat32_min_data << " B, LoaderData protected\n";
}

// ============================================================================
// 17.5: Cluster address math, ReadName, ls filtering, L3 cap & L4 signed char
// ============================================================================
template <typename T>
const T* GetSectorByCluster(const std::vector<uint8_t>& vol,
                            uint64_t cluster,
                            uint64_t reserved = 32,
                            uint64_t num_fats = 2,
                            uint64_t fat_size_32 = 1588,
                            uint64_t spc = 2,
                            uint64_t bps = 512) {
  const uint64_t sec = fat::ClusterToSector(cluster, reserved, num_fats, fat_size_32, spc);
  const size_t offset = static_cast<size_t>(sec * bps);
  assert(offset + sizeof(T) <= vol.size());
  return reinterpret_cast<const T*>(vol.data() + offset);
}

void VerifySection17_5() {
  const uint64_t c2_sec = fat::ClusterToSector(2, 32, 2, 1588, 2);
  const uint64_t c5_sec = fat::ClusterToSector(5, 32, 2, 1588, 2);
  assert(c2_sec == 3208 && c2_sec * 512 == 0x191000);
  assert(c5_sec == 3214 && c5_sec * 512 == 0x191C00);

  // Build synthetic single-cluster root dir with 32 slots (1024 B)
  std::array<fat::DirectoryEntry, 32> root{};
  auto set_ent = [&](size_t idx, const char name11[11], fat::Attribute attr) {
    std::memcpy(root[idx].name, name11, 11);
    root[idx].attr = attr;
  };
  set_ent(0, "MIKAN OS   ", fat::Attribute::kVolumeID);
  set_ent(1, "\xE5" "OLD    TXT", fat::Attribute::kArchive);
  set_ent(2, "LONGNAME   ", fat::Attribute::kLongName);
  set_ent(3, "KERNEL  ELF", fat::Attribute::kArchive);
  set_ent(4, "EFI        ", fat::Attribute::kDirectory);
  root[5].name[0] = 0x00;

  auto run_ls = [&](bool buggy_signed_e5, bool filter_vol_id) {
    std::vector<std::string> out;
    for (size_t i = 0; i < root.size(); ++i) {
      const auto& ent = root[i];
      if (ent.name[0] == 0x00) break;
      if (buggy_signed_e5) {
        // Demonstrates L4: signed char 0xE5 promotes to -27, never equal to 0xE5 (229)
        const int promoted = static_cast<signed char>(ent.name[0]);
        const int target = 0xE5;
        if (promoted == target) continue;
      } else {
        if (ent.name[0] == 0xE5) continue;
      }
      if (ent.attr == fat::Attribute::kLongName) continue;
      if (filter_vol_id && ent.attr == fat::Attribute::kVolumeID) continue;
      char base[9]{}, ext[4]{};
      fat::ReadName(ent, base, ext);
      std::string s = base;
      if (ext[0] != '\0') {
        s += '.';
        s += ext;
      }
      out.push_back(s);
    }
    return out;
  };

  const auto normal = run_ls(false, false);
  assert((normal == std::vector<std::string>{"MIKAN OS", "KERNEL.ELF", "EFI"}));

  const auto buggy = run_ls(true, false);
  assert(buggy.size() == normal.size() + 1);  // L4: deleted entry leaked

  const auto filtered = run_ls(false, true);
  assert((filtered == std::vector<std::string>{"KERNEL.ELF", "EFI"}));  // L2: VolumeID filtered

  // Verify GetSectorByCluster<T> helper with a tiny mock volume
  std::vector<uint8_t> mock_vol(2048, 0);
  std::memcpy(mock_vol.data() + 1024, "MIKAN", 5);
  const auto* p = GetSectorByCluster<char>(mock_vol, 2, 0, 2, 1, 2, 512);
  assert(std::memcmp(p, "MIKAN", 5) == 0);

  std::cout << "[17.5] OK: c2=0x191000, c5=0x191C00, ls filters, L3 32-slot cap, L4 signed 0xE5 leak verified\n";
}

}  // namespace mikan_ch17_ex

int main() {
  std::cout << "=== Chapter 17 Comprehensive Exercises (C++20 Verification) ===\n";
  mikan_ch17_ex::VerifySection17_1();
  mikan_ch17_ex::VerifySection17_2();
  mikan_ch17_ex::VerifySection17_3();
  mikan_ch17_ex::VerifySection17_4();
  mikan_ch17_ex::VerifySection17_5();
  std::cout << "All Chapter 17 exercises verified successfully!\n";
  return 0;
}
