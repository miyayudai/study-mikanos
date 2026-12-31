#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace ch17_bpb {

// Exact mirror of MikanOS kernel/fat.hpp: struct BPB (90 bytes, packed)
struct BPB {
  uint8_t jump_boot[3];         // 0x00 (0)
  char oem_name[8];             // 0x03 (3)
  uint16_t bytes_per_sector;    // 0x0B (11) - unaligned!
  uint8_t sectors_per_cluster;  // 0x0D (13)
  uint16_t reserved_sector_count; // 0x0E (14)
  uint8_t num_fats;             // 0x10 (16)
  uint16_t root_entry_count;    // 0x11 (17) - unaligned!
  uint16_t total_sectors_16;    // 0x13 (19) - unaligned!
  uint8_t media;                // 0x15 (21)
  uint16_t fat_size_16;         // 0x16 (22)
  uint16_t sectors_per_track;   // 0x18 (24)
  uint16_t num_heads;           // 0x1A (26)
  uint32_t hidden_sectors;      // 0x1C (28)
  uint32_t total_sectors_32;    // 0x20 (32)
  // --- FAT32 Extended BPB starts at offset 0x24 (36) ---
  uint32_t fat_size_32;         // 0x24 (36)
  uint16_t ext_flags;           // 0x28 (40)
  uint16_t fs_version;          // 0x2A (42)
  uint32_t root_cluster;        // 0x2C (44)
  uint16_t fs_info;             // 0x30 (48)
  uint16_t backup_boot_sector;  // 0x32 (50)
  uint8_t reserved[12];         // 0x34 (52)
  uint8_t drive_number;         // 0x40 (64)
  uint8_t reserved1;            // 0x41 (65)
  uint8_t boot_signature;       // 0x42 (66)
  uint32_t volume_id;           // 0x43 (67) - unaligned!
  char volume_label[11];        // 0x47 (71)
  char fs_type[8];              // 0x52 (82)
} __attribute__((packed));

// Faulty unpacked version to demonstrate pitfall B1 (compiler alignment padding)
struct UnpackedBPB {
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

// Compile-time layout invariants (packed BPB)
static_assert(sizeof(BPB) == 90);
static_assert(offsetof(BPB, jump_boot) == 0x00);
static_assert(offsetof(BPB, oem_name) == 0x03);
static_assert(offsetof(BPB, bytes_per_sector) == 0x0B);
static_assert(offsetof(BPB, sectors_per_cluster) == 0x0D);
static_assert(offsetof(BPB, reserved_sector_count) == 0x0E);
static_assert(offsetof(BPB, num_fats) == 0x10);
static_assert(offsetof(BPB, root_entry_count) == 0x11);
static_assert(offsetof(BPB, total_sectors_16) == 0x13);
static_assert(offsetof(BPB, media) == 0x15);
static_assert(offsetof(BPB, fat_size_16) == 0x16);
static_assert(offsetof(BPB, sectors_per_track) == 0x18);
static_assert(offsetof(BPB, num_heads) == 0x1A);
static_assert(offsetof(BPB, hidden_sectors) == 0x1C);
static_assert(offsetof(BPB, total_sectors_32) == 0x20);
static_assert(offsetof(BPB, fat_size_32) == 0x24);
static_assert(offsetof(BPB, ext_flags) == 0x28);
static_assert(offsetof(BPB, fs_version) == 0x2A);
static_assert(offsetof(BPB, root_cluster) == 0x2C);
static_assert(offsetof(BPB, fs_info) == 0x30);
static_assert(offsetof(BPB, backup_boot_sector) == 0x32);
static_assert(offsetof(BPB, reserved) == 0x34);
static_assert(offsetof(BPB, drive_number) == 0x40);
static_assert(offsetof(BPB, reserved1) == 0x41);
static_assert(offsetof(BPB, boot_signature) == 0x42);
static_assert(offsetof(BPB, volume_id) == 0x43);
static_assert(offsetof(BPB, volume_label) == 0x47);
static_assert(offsetof(BPB, fs_type) == 0x52);

// Compile-time proof of pitfall B1 (padding breaks BPB offsets)
static_assert(sizeof(UnpackedBPB) > sizeof(BPB));
static_assert(offsetof(UnpackedBPB, bytes_per_sector) == 0x0C);  // shifted by +1!
static_assert(offsetof(UnpackedBPB, fat_size_32) != offsetof(BPB, fat_size_32));

// Compile-time proof of pitfall B4 (unaligned multi-byte fields in packed BPB)
static_assert(offsetof(BPB, bytes_per_sector) % alignof(uint16_t) != 0);
static_assert(offsetof(BPB, root_entry_count) % alignof(uint16_t) != 0);
static_assert(offsetof(BPB, total_sectors_16) % alignof(uint16_t) != 0);
static_assert(offsetof(BPB, volume_id) % alignof(uint32_t) != 0);

// UBSan-safe little-endian readers from raw byte buffer (no unaligned pointer cast)
constexpr uint16_t ReadLe16(const uint8_t* p) noexcept {
  return static_cast<uint16_t>(p[0]) |
         static_cast<uint16_t>(static_cast<uint16_t>(p[1]) << 8U);
}

constexpr uint32_t ReadLe32(const uint8_t* p) noexcept {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8U) |
         (static_cast<uint32_t>(p[2]) << 16U) |
         (static_cast<uint32_t>(p[3]) << 24U);
}

// Safely decode a packed BPB using memcpy (strict-aliasing & alignment safe)
inline BPB DecodeBpbSafe(const std::array<uint8_t, 512>& sector) noexcept {
  BPB bpb{};
  std::memcpy(&bpb, sector.data(), sizeof(BPB));
  return bpb;
}

constexpr bool IsPowerOfTwo(uint32_t v) noexcept {
  return v != 0U && (v & (v - 1U)) == 0U;
}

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

struct BpbLayout {
  uint64_t bytes_per_sector;
  uint64_t sectors_per_cluster;
  uint64_t bytes_per_cluster;
  uint64_t total_sectors;
  uint64_t reserved_sectors;
  uint64_t num_fats;
  uint64_t fat_size_sectors;
  uint64_t fat1_start_sector;
  uint64_t fat2_start_sector;  // 0 if num_fats < 2
  uint64_t root_dir_start_sector;
  uint64_t root_dir_sectors;
  uint64_t first_data_sector;
  uint64_t data_sectors;
  uint64_t count_of_clusters;
  FatType fat_type;

  constexpr uint64_t ClusterToSector(uint64_t cluster) const {
    if (cluster < 2ULL) {
      throw std::invalid_argument("cluster must be >= 2");
    }
    return first_data_sector + (cluster - 2ULL) * sectors_per_cluster;
  }

  constexpr uint64_t ClusterToByteOffset(uint64_t cluster) const {
    return ClusterToSector(cluster) * bytes_per_sector;
  }

  constexpr uint64_t FatEntryByteOffset(uint64_t cluster, uint64_t fat_index = 0) const {
    const uint64_t fat_base = (fat1_start_sector + fat_index * fat_size_sectors) * bytes_per_sector;
    return fat_base + cluster * 4ULL;  // FAT32: 4 bytes/entry
  }
};

struct ValidationResult {
  bool ok = true;
  std::vector<std::string_view> errors;
};

// Mirror Microsoft fatgen103 validation checks (B2, B3, B5, B6)
inline ValidationResult ValidateBpbFat32(const std::array<uint8_t, 512>& sector) {
  ValidationResult res;
  const uint16_t bps = ReadLe16(&sector[0x0B]);
  const uint8_t spc = sector[0x0D];
  const uint16_t rsv = ReadLe16(&sector[0x0E]);
  const uint8_t num_fats = sector[0x10];
  const uint16_t root_entries = ReadLe16(&sector[0x11]);
  const uint16_t tot16 = ReadLe16(&sector[0x13]);
  const uint16_t fsz16 = ReadLe16(&sector[0x16]);
  const uint32_t tot32 = ReadLe32(&sector[0x20]);
  const uint32_t fsz32 = ReadLe32(&sector[0x24]);
  const uint32_t root_clu = ReadLe32(&sector[0x2C]);
  const uint8_t boot_sig_ext = sector[0x42];
  const uint16_t trailer_sig = ReadLe16(&sector[0x1FE]);

  if (!(bps == 512U || bps == 1024U || bps == 2048U || bps == 4096U)) {
    res.ok = false;
    res.errors.push_back("invalid bytes_per_sector");
  }
  if (!IsPowerOfTwo(spc) || spc > 128U) {
    res.ok = false;
    res.errors.push_back("invalid sectors_per_cluster");
  }
  if (rsv == 0U) {
    res.ok = false;
    res.errors.push_back("reserved_sector_count must be >= 1");
  }
  if (num_fats == 0U) {
    res.ok = false;
    res.errors.push_back("num_fats must be >= 1");
  }
  if (root_entries != 0U) {
    res.ok = false;
    res.errors.push_back("FAT32 root_entry_count must be 0");
  }
  if (tot16 != 0U || tot32 == 0U) {
    res.ok = false;
    res.errors.push_back("FAT32 requires total_sectors_16 == 0 and total_sectors_32 > 0");
  }
  if (fsz16 != 0U || fsz32 == 0U) {
    res.ok = false;
    res.errors.push_back("FAT32 requires fat_size_16 == 0 and fat_size_32 > 0");
  }
  if (root_clu < 2U) {
    res.ok = false;
    res.errors.push_back("FAT32 root_cluster must be >= 2");
  }
  if (boot_sig_ext != 0x29U) {
    res.ok = false;
    res.errors.push_back("extended boot_signature must be 0x29");
  }
  if (trailer_sig != 0xAA55U) {
    res.ok = false;
    res.errors.push_back("boot sector signature at 0x1FE must be 0x55 0xAA (LE 0xAA55)");
  }
  if (res.ok) {
    const uint64_t first_data = static_cast<uint64_t>(rsv) + static_cast<uint64_t>(num_fats) * fsz32;
    if (tot32 <= first_data) {
      res.ok = false;
      res.errors.push_back("total_sectors_32 <= first_data_sector");
    } else {
      const uint64_t count_clusters = (static_cast<uint64_t>(tot32) - first_data) / spc;
      if (count_clusters < 65525ULL) {
        res.ok = false;
        res.errors.push_back("CountOfClusters < 65525 (not FAT32 by fatgen103)");
      }
    }
  }
  return res;
}

inline BpbLayout ComputeLayoutFromSector(const std::array<uint8_t, 512>& sector) {
  const uint64_t bps = ReadLe16(&sector[0x0B]);
  const uint64_t spc = sector[0x0D];
  const uint64_t rsv = ReadLe16(&sector[0x0E]);
  const uint64_t num_fats = sector[0x10];
  const uint64_t root_entries = ReadLe16(&sector[0x11]);
  const uint64_t tot16 = ReadLe16(&sector[0x13]);
  const uint64_t fsz16 = ReadLe16(&sector[0x16]);
  const uint64_t tot32 = ReadLe32(&sector[0x20]);
  const uint64_t fsz32 = ReadLe32(&sector[0x24]);

  if (bps == 0ULL || spc == 0ULL) {
    throw std::invalid_argument("bytes_per_sector and sectors_per_cluster must be non-zero");
  }

  const uint64_t root_dir_sectors = (root_entries * 32ULL + (bps - 1ULL)) / bps;
  const uint64_t fat_sz = (fsz16 != 0ULL) ? fsz16 : fsz32;
  const uint64_t tot_sec = (tot16 != 0ULL) ? tot16 : tot32;
  const uint64_t fat1_start = rsv;
  const uint64_t fat2_start = (num_fats >= 2ULL) ? (rsv + fat_sz) : 0ULL;
  const uint64_t root_dir_start = rsv + num_fats * fat_sz;
  const uint64_t first_data = root_dir_start + root_dir_sectors;
  const uint64_t data_sectors = (tot_sec > first_data) ? (tot_sec - first_data) : 0ULL;
  const uint64_t count_clusters = data_sectors / spc;

  FatType type = FatType::kFAT32;
  if (count_clusters < 4085ULL) {
    type = FatType::kFAT12;
  } else if (count_clusters < 65525ULL) {
    type = FatType::kFAT16;
  }

  return BpbLayout{
      .bytes_per_sector = bps,
      .sectors_per_cluster = spc,
      .bytes_per_cluster = bps * spc,
      .total_sectors = tot_sec,
      .reserved_sectors = rsv,
      .num_fats = num_fats,
      .fat_size_sectors = fat_sz,
      .fat1_start_sector = fat1_start,
      .fat2_start_sector = fat2_start,
      .root_dir_start_sector = root_dir_start,
      .root_dir_sectors = root_dir_sectors,
      .first_data_sector = first_data,
      .data_sectors = data_sectors,
      .count_of_clusters = count_clusters,
      .fat_type = type,
  };
}

// Exact first 90 bytes generated by:
//   mkfs.fat -n 'MIKAN OS' -s 2 -f 2 -R 32 -F 32 -i 2323edb3 disk_200m.img
inline std::array<uint8_t, 512> MakeMikanOsDemoBootSector() noexcept {
  constexpr std::array<uint8_t, 90> kHeader = {
      0xeb, 0x58, 0x90, 0x6d, 0x6b, 0x66, 0x73, 0x2e, 0x66, 0x61, 0x74, 0x00, 0x02, 0x02, 0x20, 0x00,
      0x02, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x00, 0x00, 0x20, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x40, 0x06, 0x00, 0x34, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
      0x01, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x80, 0x00, 0x29, 0xb3, 0xed, 0x23, 0x23, 0x4d, 0x49, 0x4b, 0x41, 0x4e, 0x20, 0x4f, 0x53, 0x20,
      0x20, 0x20, 0x46, 0x41, 0x54, 0x33, 0x32, 0x20, 0x20, 0x20,
  };
  std::array<uint8_t, 512> sec{};
  std::memcpy(sec.data(), kHeader.data(), kHeader.size());
  sec[510] = 0x55;
  sec[511] = 0xAA;
  return sec;
}

}  // namespace ch17_bpb

int main() {
  using namespace ch17_bpb;

  // 1. Packed vs unpacked layout proof (B1, B4)
  std::cout << "[1] Struct layout: sizeof(BPB)=" << sizeof(BPB)
            << ", sizeof(UnpackedBPB)=" << sizeof(UnpackedBPB)
            << ", offsetof(bytes_per_sector): packed=" << offsetof(BPB, bytes_per_sector)
            << " vs unpacked=" << offsetof(UnpackedBPB, bytes_per_sector) << '\n';

  // 2. Decode authentic MikanOS 200 MiB FAT32 boot sector safely (B2, B4)
  const auto sector = MakeMikanOsDemoBootSector();
  const BPB bpb = DecodeBpbSafe(sector);
  const auto val = ValidateBpbFat32(sector);
  assert(val.ok && val.errors.empty());

  assert(ReadLe16(&sector[0x0B]) == 512U);
  assert(ReadLe16(&sector[0x0E]) == 32U);
  assert(ReadLe32(&sector[0x20]) == 409600U);
  assert(ReadLe32(&sector[0x24]) == 1588U);
  assert(ReadLe32(&sector[0x2C]) == 2U);
  assert(ReadLe16(&sector[0x30]) == 1U);
  assert(ReadLe16(&sector[0x32]) == 6U);
  assert(ReadLe16(&sector[0x1FE]) == 0xAA55U);

  assert(std::string_view(bpb.oem_name, 8) == "mkfs.fat");
  assert(std::string_view(bpb.volume_label, 11) == "MIKAN OS   ");
  assert(std::string_view(bpb.fs_type, 8) == "FAT32   ");

  const BpbLayout layout = ComputeLayoutFromSector(sector);
  assert(layout.bytes_per_cluster == 1024ULL);
  assert(layout.fat1_start_sector == 32ULL);
  assert(layout.fat2_start_sector == 1620ULL);
  assert(layout.root_dir_sectors == 0ULL);
  assert(layout.first_data_sector == 3208ULL);
  assert(layout.data_sectors == 406392ULL);
  assert(layout.count_of_clusters == 203196ULL);
  assert(layout.fat_type == FatType::kFAT32);

  // Verify FAT size formula: ceil((count_of_clusters + 2) * 4 / 512) == 1588
  const uint64_t expected_fat_sectors = ((layout.count_of_clusters + 2ULL) * 4ULL + 511ULL) / 512ULL;
  assert(expected_fat_sectors == layout.fat_size_sectors);

  // Verify region byte offsets and cluster address math
  assert(layout.fat1_start_sector * 512ULL == 0x4000ULL);
  assert(layout.fat2_start_sector * 512ULL == 0xCA800ULL);
  assert(layout.ClusterToSector(2) == 3208ULL);
  assert(layout.ClusterToByteOffset(2) == 0x191000ULL);
  assert(layout.ClusterToSector(5) == 3214ULL);
  assert(layout.ClusterToByteOffset(5) == 3214ULL * 512ULL);
  assert(layout.FatEntryByteOffset(2, 0) == 0x4000ULL + 8ULL);
  assert(layout.FatEntryByteOffset(2, 1) == 0xCA800ULL + 8ULL);

  std::cout << "[2] MikanOS 200MiB FAT32 decoded: bps=" << layout.bytes_per_sector
            << ", spc=" << layout.sectors_per_cluster
            << ", cluster_bytes=" << layout.bytes_per_cluster
            << ", first_data=" << layout.first_data_sector
            << " (0x" << std::hex << layout.ClusterToByteOffset(2) << std::dec << ")"
            << ", clusters=" << layout.count_of_clusters
            << " (" << FatTypeName(layout.fat_type) << ")\n";

  // 3. Demonstrate ext_flags bitfield (B6)
  const uint16_t ext_flags = ReadLe16(&sector[0x28]);
  const bool mirroring_disabled = (ext_flags & 0x0080U) != 0U;
  const uint16_t active_fat = ext_flags & 0x000FU;
  assert(!mirroring_disabled && active_fat == 0U);
  std::cout << "[3] ext_flags=0x" << std::hex << ext_flags << std::dec
            << " -> mirroring=" << (mirroring_disabled ? "OFF" : "ON")
            << ", active_fat=" << active_fat << '\n';

  // 4. Verify why MikanOS passes -s 2 (vs -s 8 which yields FAT16 on 200 MiB) (B3, B5)
  auto sec_s8 = sector;
  sec_s8[0x0D] = 8;  // 8 sectors/cluster = 4 KiB
  const auto val_s8 = ValidateBpbFat32(sec_s8);
  assert(!val_s8.ok);
  const BpbLayout layout_s8 = ComputeLayoutFromSector(sec_s8);
  assert(layout_s8.fat_type == FatType::kFAT16);
  std::cout << "[4] -s 8 on 200MiB -> clusters=" << layout_s8.count_of_clusters
            << " (" << FatTypeName(layout_s8.fat_type) << " < 65525, rejected as FAT32)\n";

  // 5. Fault injection checks (B2, B3, B5, B6)
  auto bad_sig = sector;
  bad_sig[510] = 0xAA;
  bad_sig[511] = 0x55;  // swapped endianness!
  assert(!ValidateBpbFat32(bad_sig).ok);

  auto bad_bps = sector;
  bad_bps[0x0B] = 0x00;
  bad_bps[0x0C] = 0x03;  // 768 bytes/sector (invalid)
  assert(!ValidateBpbFat32(bad_bps).ok);

  auto bad_spc = sector;
  bad_spc[0x0D] = 3;  // non-power-of-two
  assert(!ValidateBpbFat32(bad_spc).ok);

  auto bad_root_entries = sector;
  bad_root_entries[0x11] = 0x00;
  bad_root_entries[0x12] = 0x02;  // 512 (FAT16 style)
  assert(!ValidateBpbFat32(bad_root_entries).ok);

  auto bad_root_cluster = sector;
  bad_root_cluster[0x2C] = 1;  // invalid (< 2)
  assert(!ValidateBpbFat32(bad_root_cluster).ok);

  // FAT16 fixed Root Dir layout example: 512 entries * 32 B / 512 B = 32 sectors
  std::array<uint8_t, 512> fat16{};
  fat16[0x0B] = 0x00; fat16[0x0C] = 0x02;  // bps = 512
  fat16[0x0D] = 4;                          // spc = 4 (2 KiB cluster)
  fat16[0x0E] = 1; fat16[0x0F] = 0;         // reserved = 1
  fat16[0x10] = 2;                          // num_fats = 2
  fat16[0x11] = 0x00; fat16[0x12] = 0x02;   // root_entry_count = 512
  fat16[0x13] = 0x00; fat16[0x14] = 0x80;   // total_sectors_16 = 32768 (16 MiB)
  fat16[0x16] = 32; fat16[0x17] = 0;        // fat_size_16 = 32
  const BpbLayout l16 = ComputeLayoutFromSector(fat16);
  assert(l16.root_dir_start_sector == 65ULL);
  assert(l16.root_dir_sectors == 32ULL);
  assert(l16.first_data_sector == 97ULL);
  assert(l16.fat_type == FatType::kFAT16);

  // Verify 64-bit byte offset avoids 32-bit overflow (B5)
  std::array<uint8_t, 512> fat32_8g = sector;
  fat32_8g[0x0D] = 64;  // 32 KiB cluster
  const BpbLayout l8g = ComputeLayoutFromSector(fat32_8g);
  const uint64_t big_off = l8g.ClusterToByteOffset(200000ULL);
  assert(big_off > 0xFFFFFFFFULL);

  std::cout << "[5] Fault injections verified (B1-B6): swapped 0xAA55, bps=768, spc=3, "
               "root_entries=512, root_cluster=1, FAT16 root_dir_sectors=32, 64-bit offset="
            << big_off << " B\n";
  std::cout << "ALL CHAPTER 17.2 FAT BPB CHECKS PASSED!\n";
  return 0;
}
