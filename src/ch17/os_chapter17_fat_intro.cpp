#include <array>
#include <cassert>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace ch17 {

enum class FatType {
  kFAT12,
  kFAT16,
  kFAT32,
};

constexpr std::string_view FatTypeName(FatType t) noexcept {
  switch (t) {
    case FatType::kFAT12: return "FAT12";
    case FatType::kFAT16: return "FAT16";
    case FatType::kFAT32: return "FAT32";
  }
  return "UNKNOWN";
}

// Microsoft FAT Specification (fatgen103):
// Volume FAT type is determined ONLY by CountOfClusters, NOT by fs_type string!
constexpr FatType ClassifyFatByClusterCount(uint64_t count_of_clusters) noexcept {
  if (count_of_clusters < 4085ULL) {
    return FatType::kFAT12;
  }
  if (count_of_clusters < 65525ULL) {
    return FatType::kFAT16;
  }
  return FatType::kFAT32;
}

constexpr uint32_t kFat32EntryMask = 0x0FFFFFFFU;
constexpr uint32_t kFat32FreeCluster = 0x00000000U;
constexpr uint32_t kFat32BadCluster = 0x0FFFFFF7U;
constexpr uint32_t kFat32EocMin = 0x0FFFFFF8U;
constexpr uint32_t kFat32EocDefault = 0x0FFFFFFFU;

constexpr uint16_t kFat16BadCluster = 0xFFF7U;
constexpr uint16_t kFat16EocMin = 0xFFF8U;

constexpr uint16_t kFat12BadCluster = 0x0FF7U;
constexpr uint16_t kFat12EocMin = 0x0FF8U;

constexpr uint32_t MaskFat32Entry(uint32_t raw_entry) noexcept {
  return raw_entry & kFat32EntryMask;
}

constexpr bool IsFat32Eoc(uint32_t raw_entry) noexcept {
  return MaskFat32Entry(raw_entry) >= kFat32EocMin;
}

constexpr bool IsFat32Bad(uint32_t raw_entry) noexcept {
  return MaskFat32Entry(raw_entry) == kFat32BadCluster;
}

constexpr bool IsFat32Free(uint32_t raw_entry) noexcept {
  return MaskFat32Entry(raw_entry) == kFat32FreeCluster;
}

constexpr uint64_t RequiredClusters(uint64_t file_size, uint64_t cluster_size) noexcept {
  if (file_size == 0 || cluster_size == 0) {
    return 0;
  }
  return (file_size + cluster_size - 1) / cluster_size;
}

constexpr uint64_t AllocatedBytes(uint64_t file_size, uint64_t cluster_size) noexcept {
  return RequiredClusters(file_size, cluster_size) * cluster_size;
}

constexpr uint64_t SlackBytes(uint64_t file_size, uint64_t cluster_size) noexcept {
  if (file_size == 0 || cluster_size == 0) {
    return 0;
  }
  const uint64_t rem = file_size % cluster_size;
  return rem == 0 ? 0 : (cluster_size - rem);
}

constexpr uint64_t FatTableBytes(FatType t, uint64_t total_entries) noexcept {
  switch (t) {
    case FatType::kFAT12: return (total_entries * 3ULL + 1ULL) / 2ULL;
    case FatType::kFAT16: return total_entries * 2ULL;
    case FatType::kFAT32: return total_entries * 4ULL;
  }
  return 0;
}

struct Fat32Geometry {
  uint16_t bytes_per_sector;
  uint8_t sectors_per_cluster;
  uint16_t reserved_sector_count;
  uint8_t num_fats;
  uint32_t fat_size_32;
  uint32_t root_cluster;
  uint32_t total_sectors_32;

  constexpr uint64_t ClusterSizeBytes() const noexcept {
    return static_cast<uint64_t>(bytes_per_sector) * static_cast<uint64_t>(sectors_per_cluster);
  }

  constexpr uint64_t FirstDataSector() const noexcept {
    return static_cast<uint64_t>(reserved_sector_count) +
           static_cast<uint64_t>(num_fats) * static_cast<uint64_t>(fat_size_32);
  }

  constexpr uint64_t DataSectorCount() const noexcept {
    const uint64_t first = FirstDataSector();
    return total_sectors_32 > first ? (static_cast<uint64_t>(total_sectors_32) - first) : 0;
  }

  constexpr uint64_t CountOfClusters() const noexcept {
    return DataSectorCount() / static_cast<uint64_t>(sectors_per_cluster);
  }

  constexpr uint64_t ClusterToSector(uint64_t cluster) const {
    if (cluster < 2) {
      throw std::invalid_argument("FAT cluster number must be >= 2");
    }
    return FirstDataSector() +
           (cluster - 2ULL) * static_cast<uint64_t>(sectors_per_cluster);
  }

  constexpr uint64_t ClusterToByteOffset(uint64_t cluster) const {
    return ClusterToSector(cluster) * static_cast<uint64_t>(bytes_per_sector);
  }
};

// FAT12 packed 12-bit entry read/write (little-endian)
inline uint16_t ReadFat12Entry(const std::vector<uint8_t>& fat, uint32_t cluster) {
  const size_t offset = static_cast<size_t>(cluster) + (static_cast<size_t>(cluster) / 2U);
  if (offset + 1 >= fat.size()) {
    throw std::out_of_range("FAT12 offset out of range");
  }
  const uint16_t pair = static_cast<uint16_t>(fat[offset]) |
                        static_cast<uint16_t>(static_cast<uint16_t>(fat[offset + 1]) << 8U);
  return (cluster & 1U) == 0U ? static_cast<uint16_t>(pair & 0x0FFFU)
                              : static_cast<uint16_t>(pair >> 4U);
}

inline void WriteFat12Entry(std::vector<uint8_t>& fat, uint32_t cluster, uint16_t value) {
  const size_t offset = static_cast<size_t>(cluster) + (static_cast<size_t>(cluster) / 2U);
  if (offset + 1 >= fat.size()) {
    throw std::out_of_range("FAT12 offset out of range");
  }
  value &= 0x0FFFU;
  if ((cluster & 1U) == 0U) {
    fat[offset] = static_cast<uint8_t>(value & 0xFFU);
    fat[offset + 1] = static_cast<uint8_t>((fat[offset + 1] & 0xF0U) | ((value >> 8U) & 0x0FU));
  } else {
    fat[offset] = static_cast<uint8_t>((fat[offset] & 0x0FU) | ((value << 4U) & 0xF0U));
    fat[offset + 1] = static_cast<uint8_t>((value >> 4U) & 0xFFU);
  }
}

struct ChainResult {
  std::vector<uint32_t> clusters;
  bool cycle_detected = false;
  bool bad_cluster_hit = false;
  bool out_of_bounds = false;
};

inline ChainResult TraceFat32Chain(const std::vector<uint32_t>& fat, uint32_t start_cluster) {
  ChainResult res;
  if (start_cluster < 2U || start_cluster >= fat.size()) {
    res.out_of_bounds = true;
    return res;
  }

  std::unordered_set<uint32_t> visited;
  uint32_t current = start_cluster;
  while (true) {
    if (visited.contains(current)) {
      res.cycle_detected = true;
      break;
    }
    if (current < 2U || current >= fat.size()) {
      res.out_of_bounds = true;
      break;
    }
    visited.insert(current);
    res.clusters.push_back(current);

    const uint32_t raw = fat[current];
    const uint32_t next = MaskFat32Entry(raw);
    if (IsFat32Eoc(raw)) {
      break;
    }
    if (IsFat32Bad(raw)) {
      res.bad_cluster_hit = true;
      break;
    }
    if (IsFat32Free(raw)) {
      res.out_of_bounds = true;
      break;
    }
    current = next;
  }
  return res;
}

// Compile-time invariants (Microsoft fatgen103)
static_assert(ClassifyFatByClusterCount(0) == FatType::kFAT12);
static_assert(ClassifyFatByClusterCount(4084) == FatType::kFAT12);
static_assert(ClassifyFatByClusterCount(4085) == FatType::kFAT16);
static_assert(ClassifyFatByClusterCount(65524) == FatType::kFAT16);
static_assert(ClassifyFatByClusterCount(65525) == FatType::kFAT32);

static_assert(MaskFat32Entry(0xF0000003U) == 3U);
static_assert(MaskFat32Entry(0x1FFFFFF8U) == 0x0FFFFFF8U);
static_assert(IsFat32Eoc(0x0FFFFFF8U));
static_assert(IsFat32Eoc(0x0FFFFFFFU));
static_assert(IsFat32Eoc(0xAFFFFFF8U));
static_assert(!IsFat32Eoc(0x0FFFFFF7U));
static_assert(IsFat32Bad(0x0FFFFFF7U));
static_assert(IsFat32Bad(0xF0000000U | 0x0FFFFFF7U));
static_assert(IsFat32Free(0xF0000000U));

static_assert(RequiredClusters(0, 4096) == 0);
static_assert(RequiredClusters(1, 4096) == 1);
static_assert(RequiredClusters(4096, 4096) == 1);
static_assert(RequiredClusters(4097, 4096) == 2);
static_assert(SlackBytes(0, 4096) == 0);
static_assert(SlackBytes(100, 4096) == 3996);
static_assert(SlackBytes(4096, 4096) == 0);
static_assert(SlackBytes(5000, 4096) == 3192);
static_assert(AllocatedBytes(5000, 4096) == 8192);

static_assert(FatTableBytes(FatType::kFAT12, 4096) == 6144);
static_assert(FatTableBytes(FatType::kFAT16, 65536) == 131072);
static_assert(FatTableBytes(FatType::kFAT32, 65536) == 262144);

constexpr Fat32Geometry kDemoMikanFat32{
    .bytes_per_sector = 512,
    .sectors_per_cluster = 8,
    .reserved_sector_count = 32,
    .num_fats = 2,
    .fat_size_32 = 520,
    .root_cluster = 2,
    .total_sectors_32 = 525392,  // ~256.5 MiB
};
static_assert(kDemoMikanFat32.ClusterSizeBytes() == 4096ULL);
static_assert(kDemoMikanFat32.FirstDataSector() == 1072ULL);
static_assert(kDemoMikanFat32.CountOfClusters() == 65540ULL);
static_assert(ClassifyFatByClusterCount(kDemoMikanFat32.CountOfClusters()) == FatType::kFAT32);

}  // namespace ch17

int main() {
  using namespace ch17;

  // 1. Verify FAT12/16/32 classification boundaries (F1)
  const std::array<uint64_t, 5> boundaries = {4084, 4085, 65524, 65525, 100000};
  std::cout << "[1] FAT Type Classification by CountOfClusters (fatgen103)\n";
  for (uint64_t c : boundaries) {
    std::cout << "  clusters=" << std::setw(6) << c << " -> " << FatTypeName(ClassifyFatByClusterCount(c)) << '\n';
  }
  assert(ClassifyFatByClusterCount(4084) == FatType::kFAT12);
  assert(ClassifyFatByClusterCount(4085) == FatType::kFAT16);
  assert(ClassifyFatByClusterCount(65524) == FatType::kFAT16);
  assert(ClassifyFatByClusterCount(65525) == FatType::kFAT32);

  // 2. Verify Demo FAT32 volume geometry (F3, F4)
  const uint64_t c2_sector = kDemoMikanFat32.ClusterToSector(2);
  const uint64_t c5_sector = kDemoMikanFat32.ClusterToSector(5);
  const uint64_t c5_offset = kDemoMikanFat32.ClusterToByteOffset(5);
  assert(c2_sector == 1072ULL);
  assert(c5_sector == 1072ULL + 3ULL * 8ULL);
  assert(c5_offset == c5_sector * 512ULL);

  // Verify cluster < 2 is rejected (F3)
  bool rejected_zero = false;
  try {
    (void)kDemoMikanFat32.ClusterToSector(0);
  } catch (const std::invalid_argument&) {
    rejected_zero = true;
  }
  assert(rejected_zero);

  // Verify 64-bit multiplication prevents 32-bit overflow (F4)
  const Fat32Geometry large_vol{
      .bytes_per_sector = 512,
      .sectors_per_cluster = 64,
      .reserved_sector_count = 32,
      .num_fats = 2,
      .fat_size_32 = 8192,
      .root_cluster = 2,
      .total_sectors_32 = 16777216U,  // 8 GiB
  };
  const uint64_t large_offset = large_vol.ClusterToByteOffset(200000);
  assert(large_offset > 0xFFFFFFFFULL);

  std::cout << "[2] FAT32 Geometry (4 KiB cluster): first_data_sector=" << kDemoMikanFat32.FirstDataSector()
            << ", cluster#5_sector=" << c5_sector << ", cluster#5_offset=0x" << std::hex << c5_offset
            << std::dec << ", large_offset=" << large_offset << " B\n";

  // 3. Verify FAT12 packed 12-bit read/write
  std::vector<uint8_t> fat12(12, 0);
  WriteFat12Entry(fat12, 0, 0xFF8);
  WriteFat12Entry(fat12, 1, 0xFFF);
  WriteFat12Entry(fat12, 2, 0x003);
  WriteFat12Entry(fat12, 3, 0x004);
  WriteFat12Entry(fat12, 4, 0xFFF);
  WriteFat12Entry(fat12, 5, 0xFF7);
  assert(ReadFat12Entry(fat12, 0) == 0xFF8);
  assert(ReadFat12Entry(fat12, 1) == 0xFFF);
  assert(ReadFat12Entry(fat12, 2) == 0x003);
  assert(ReadFat12Entry(fat12, 3) == 0x004);
  assert(ReadFat12Entry(fat12, 4) == 0xFFF);
  assert(ReadFat12Entry(fat12, 5) == 0xFF7);
  std::cout << "[3] FAT12 packed 12-bit round-trip verified (even/odd boundaries OK)\n";

  // 4. Verify FAT32 chain traversal, 28-bit mask (F2), EOC range & cycle detection (F6)
  std::vector<uint32_t> fat32 = {
      0x0FFFFFF8U,  // 0: Media type
      0x0FFFFFFFU,  // 1: Reserved / clean flags
      0x0FFFFFF8U,  // 2: Root directory (single cluster, non-0x0FFFFFFF EOC)
      0xF0000005U,  // 3: File A -> 5 (with dirty upper 4 reserved bits!)
      0x00000000U,  // 4: Free
      0x30000008U,  // 5: File A -> 8 (with dirty upper 4 reserved bits!)
      0x0FFFFFF7U,  // 6: Bad cluster
      0x00000009U,  // 7: Corrupt loop 7 -> 9
      0xAFFFFFFEU,  // 8: File A -> EOC (0x0FFFFFFE after mask)
      0x00000007U,  // 9: Corrupt loop 9 -> 7
  };

  const ChainResult chain_root = TraceFat32Chain(fat32, 2);
  assert((chain_root.clusters == std::vector<uint32_t>{2}));
  assert(!chain_root.cycle_detected && !chain_root.bad_cluster_hit && !chain_root.out_of_bounds);

  const ChainResult chain_file_a = TraceFat32Chain(fat32, 3);
  assert((chain_file_a.clusters == std::vector<uint32_t>{3, 5, 8}));
  assert(!chain_file_a.cycle_detected && !chain_file_a.bad_cluster_hit && !chain_file_a.out_of_bounds);

  // Confirm raw comparison WITHOUT mask would fail (F2)
  assert(fat32[3] != 5U);
  assert(MaskFat32Entry(fat32[3]) == 5U);

  // Confirm exact equality with 0x0FFFFFFF would miss valid EOC 0x0FFFFFF8 / 0x0FFFFFFE (F6)
  assert(MaskFat32Entry(fat32[2]) != kFat32EocDefault && IsFat32Eoc(fat32[2]));
  assert(MaskFat32Entry(fat32[8]) != kFat32EocDefault && IsFat32Eoc(fat32[8]));

  const ChainResult chain_bad = TraceFat32Chain(fat32, 6);
  assert(chain_bad.bad_cluster_hit);

  const ChainResult chain_cycle = TraceFat32Chain(fat32, 7);
  assert(chain_cycle.cycle_detected);
  assert((chain_cycle.clusters == std::vector<uint32_t>{7, 9}));

  std::cout << "[4] FAT32 chain verified: FileA=[3->5->8->EOC], bad=6, cycle=[7->9->7]\n";

  // 5. Verify internal fragmentation / slack space math (F5)
  const uint64_t num_small_files = 1000;
  const uint64_t small_size = 100;
  const uint64_t logical_total = num_small_files * small_size;
  const uint64_t alloc_4k = num_small_files * AllocatedBytes(small_size, 4096);
  const uint64_t alloc_32k = num_small_files * AllocatedBytes(small_size, 32768);
  const uint64_t slack_32k = num_small_files * SlackBytes(small_size, 32768);
  assert(logical_total == 100000ULL);
  assert(alloc_4k == 4096000ULL);
  assert(alloc_32k == 32768000ULL);
  assert(slack_32k == 32668000ULL);

  std::cout << "[5] Slack math (1000 x 100 B): logical=" << logical_total
            << " B, alloc@4KiB=" << alloc_4k
            << " B, alloc@32KiB=" << alloc_32k
            << " B (eff=" << std::fixed << std::setprecision(3)
            << (100.0 * static_cast<double>(logical_total) / static_cast<double>(alloc_32k))
            << "%)\n";

  std::cout << "ALL CHAPTER 17.1 FAT INTRO CHECKS PASSED!\n";
  return 0;
}
