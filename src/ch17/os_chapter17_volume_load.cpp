#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace ch17_volume {

constexpr uint64_t kMiB = 1024ULL * 1024ULL;
constexpr uint64_t kVolumeLoadCapBytes = 16ULL * kMiB;  // Main.c:398

// Exact mirror of MikanOS kernel/memory_map.hpp: enum class MemoryType
enum class MemoryType : uint32_t {
  kEfiReservedMemoryType = 0,
  kEfiLoaderCode = 1,
  kEfiLoaderData = 2,
  kEfiBootServicesCode = 3,
  kEfiBootServicesData = 4,
  kEfiRuntimeServicesCode = 5,
  kEfiRuntimeServicesData = 6,
  kEfiConventionalMemory = 7,
  kEfiUnusableMemory = 8,
  kEfiACPIReclaimMemory = 9,
  kEfiACPIMemoryNVS = 10,
  kEfiMemoryMappedIO = 11,
  kEfiMemoryMappedIOPortSpace = 12,
  kEfiPalCode = 13,
  kEfiPersistentMemory = 14,
  kEfiMaxMemoryType = 15,
};

constexpr bool IsAvailable(MemoryType memory_type) noexcept {
  return memory_type == MemoryType::kEfiBootServicesCode ||
         memory_type == MemoryType::kEfiBootServicesData ||
         memory_type == MemoryType::kEfiConventionalMemory;
}

// Compile-time invariants: EfiLoaderData (volume_image) MUST remain protected!
static_assert(!IsAvailable(MemoryType::kEfiLoaderData));
static_assert(!IsAvailable(MemoryType::kEfiLoaderCode));
static_assert(IsAvailable(MemoryType::kEfiBootServicesCode));
static_assert(IsAvailable(MemoryType::kEfiBootServicesData));
static_assert(IsAvailable(MemoryType::kEfiConventionalMemory));
static_assert(kVolumeLoadCapBytes == 16777216ULL);
static_assert(kVolumeLoadCapBytes % 512ULL == 0ULL);
static_assert(kVolumeLoadCapBytes % 4096ULL == 0ULL);

enum class EfiStatus : uint64_t {
  kSuccess = 0,
  kBadBufferSize = 4,
  kBufferTooSmall = 5,
  kNotFound = 14,
  kOutOfResources = 9,
};

struct EfiBlockIoMedia {
  uint32_t media_id;
  bool media_present;
  bool logical_partition;
  bool read_only;
  bool write_caching;
  uint32_t block_size;
  uint32_t io_align;
  uint64_t last_block;  // 0-indexed! Total blocks = last_block + 1
};

struct VolumeLoadResult {
  EfiStatus status;
  bool used_fat_disk;
  uint64_t raw_media_bytes;
  uint64_t loaded_bytes;
  bool truncated;
  MemoryType alloc_memory_type;
};

constexpr uint64_t ComputeMediaBytesSafe(uint32_t block_size,
                                         uint64_t last_block) noexcept {
  return static_cast<uint64_t>(block_size) * (last_block + 1ULL);
}

// Reproduces the 32-bit multiplication overflow trap if cast is omitted
constexpr uint32_t ComputeMediaBytesBuggy32(uint32_t block_size,
                                            uint32_t last_block) noexcept {
  return block_size * (last_block + 1U);
}

// Simulates MikanLoaderPkg/Main.c: ReadFile EFI_FILE_INFO buffer check
// UINTN file_info_size = sizeof(EFI_FILE_INFO) + sizeof(CHAR16) * 12;
constexpr size_t kMikanFileInfoNameCapChars = 12;
constexpr bool CheckFileInfoBufferFits(std::string_view filename) noexcept {
  // Null-terminated CHAR16 string: length + 1 must fit in extra 12 CHAR16s
  // (UEFI spec: EFI_FILE_INFO ends with CHAR16 FileName[1], so room is 12 + 1 = 13,
  //  meaning up to 12 characters + NUL terminator safely fit.)
  return (filename.size() + 1) <= (kMikanFileInfoNameCapChars + 1);
}

VolumeLoadResult SimulateDay17aLoad(bool has_fat_disk,
                                    uint64_t fat_disk_size,
                                    const EfiBlockIoMedia& media,
                                    uint64_t available_pool_bytes) noexcept {
  if (has_fat_disk) {
    if (fat_disk_size > available_pool_bytes) {
      return {EfiStatus::kOutOfResources, true, fat_disk_size, 0, false,
              MemoryType::kEfiLoaderData};
    }
    return {EfiStatus::kSuccess, true, fat_disk_size, fat_disk_size, false,
            MemoryType::kEfiLoaderData};
  }

  const uint64_t raw_bytes =
      ComputeMediaBytesSafe(media.block_size, media.last_block);
  uint64_t volume_bytes = raw_bytes;
  bool truncated = false;
  if (volume_bytes > kVolumeLoadCapBytes) {
    volume_bytes = kVolumeLoadCapBytes;
    truncated = true;
  }

  if (media.block_size == 0 || (volume_bytes % media.block_size) != 0) {
    return {EfiStatus::kBadBufferSize, false, raw_bytes, 0, truncated,
            MemoryType::kEfiLoaderData};
  }
  if (volume_bytes > available_pool_bytes) {
    return {EfiStatus::kOutOfResources, false, raw_bytes, 0, truncated,
            MemoryType::kEfiLoaderData};
  }

  return {EfiStatus::kSuccess, false, raw_bytes, volume_bytes, truncated,
          MemoryType::kEfiLoaderData};
}

// Column 17.1: 16 MiB cap coverage over a FAT32 volume (matches Ch 17.2 BPB)
struct Fat32Coverage {
  uint64_t total_sectors;
  uint64_t first_data_sector;
  uint64_t sectors_per_cluster;
  uint64_t bytes_per_sector;
  uint64_t cap_sectors;
  uint64_t loaded_data_sectors;
  uint64_t loaded_clusters;
  uint64_t total_clusters;
  double coverage_pct;
};

constexpr Fat32Coverage ComputeFat32Coverage(uint64_t total_sectors,
                                             uint64_t reserved_sectors,
                                             uint64_t num_fats,
                                             uint64_t fat_size_32,
                                             uint64_t sectors_per_cluster,
                                             uint64_t bytes_per_sector,
                                             uint64_t cap_bytes) noexcept {
  const uint64_t first_data_sector = reserved_sectors + num_fats * fat_size_32;
  const uint64_t data_sectors =
      (total_sectors > first_data_sector) ? (total_sectors - first_data_sector) : 0;
  const uint64_t total_clusters = data_sectors / sectors_per_cluster;
  const uint64_t cap_sectors = cap_bytes / bytes_per_sector;
  const uint64_t effective_sectors =
      (total_sectors < cap_sectors) ? total_sectors : cap_sectors;
  const uint64_t loaded_data_sectors =
      (effective_sectors > first_data_sector)
          ? (effective_sectors - first_data_sector)
          : 0;
  const uint64_t loaded_clusters = loaded_data_sectors / sectors_per_cluster;
  const double pct =
      (total_clusters > 0)
          ? (100.0 * static_cast<double>(loaded_clusters) /
             static_cast<double>(total_clusters))
          : 0.0;
  return {total_sectors,     first_data_sector, sectors_per_cluster,
          bytes_per_sector,  cap_sectors,       loaded_data_sectors,
          loaded_clusters,   total_clusters,    pct};
}

// Build a realistic 256-byte prefix of the Ch 17.2 FAT32 boot sector
// (mkfs.fat -n 'MIKAN OS' -s 2 -f 2 -R 32 -F 32 -i 2323edb3, 200 MiB)
std::array<uint8_t, 256> BuildDemoBootSectorPrefix() {
  std::array<uint8_t, 256> buf{};
  // 0x00: jmp_boot = EB 58 90
  buf[0] = 0xEB;
  buf[1] = 0x58;
  buf[2] = 0x90;
  // 0x03: oem_name = "mkfs.fat"
  std::memcpy(&buf[3], "mkfs.fat", 8);
  // 0x0B: bytes_per_sector = 512 (0x0200)
  buf[0x0B] = 0x00;
  buf[0x0C] = 0x02;
  // 0x0D: sectors_per_cluster = 2
  buf[0x0D] = 0x02;
  // 0x0E: reserved_sector_count = 32 (0x0020)
  buf[0x0E] = 0x20;
  buf[0x0F] = 0x00;
  // 0x10: num_fats = 2
  buf[0x10] = 0x02;
  // 0x15: media = 0xF8
  buf[0x15] = 0xF8;
  // 0x18: sectors_per_track = 32 (0x0020)
  buf[0x18] = 0x20;
  buf[0x19] = 0x00;
  // 0x1A: num_heads = 64 (0x0040)
  buf[0x1A] = 0x40;
  buf[0x1B] = 0x00;
  // 0x20: total_sectors_32 = 409600 (0x00064000)
  buf[0x20] = 0x00;
  buf[0x21] = 0x40;
  buf[0x22] = 0x06;
  buf[0x23] = 0x00;
  // 0x24: fat_size_32 = 1588 (0x00000634)
  buf[0x24] = 0x34;
  buf[0x25] = 0x06;
  buf[0x26] = 0x00;
  buf[0x27] = 0x00;
  // 0x2C: root_cluster = 2
  buf[0x2C] = 0x02;
  // 0x30: fs_info = 1
  buf[0x30] = 0x01;
  // 0x32: backup_boot_sector = 6
  buf[0x32] = 0x06;
  // 0x40: drive_number = 0x80
  buf[0x40] = 0x80;
  // 0x42: boot_signature = 0x29
  buf[0x42] = 0x29;
  // 0x43: volume_id = 0x2323edb3 (LE)
  buf[0x43] = 0xB3;
  buf[0x44] = 0xED;
  buf[0x45] = 0x23;
  buf[0x46] = 0x23;
  // 0x47: volume_label = "MIKAN OS   "
  std::memcpy(&buf[0x47], "MIKAN OS   ", 11);
  // 0x52: fs_type = "FAT32   "
  std::memcpy(&buf[0x52], "FAT32   ", 8);
  // 0x5A: boot code stub (minimal x86 real-mode print message jump)
  buf[0x5A] = 0x0E;
  buf[0x5B] = 0x1F;
  buf[0x5C] = 0xBE;
  buf[0x5D] = 0x77;
  buf[0x5E] = 0x7C;
  return buf;
}

// Exact format mirror of vendor/mikanos commit 5b6c38c (kernel/main.cpp)
std::vector<std::string> FormatDay17aHexDump(const uint8_t* p) {
  std::vector<std::string> lines;
  lines.reserve(16);
  for (int i = 0; i < 16; ++i) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0') << std::setw(4) << (i * 16) << ":";
    for (int j = 0; j < 8; ++j) {
      oss << " " << std::setw(2) << static_cast<unsigned>(*p++);
    }
    oss << " ";
    for (int j = 0; j < 8; ++j) {
      oss << " " << std::setw(2) << static_cast<unsigned>(*p++);
    }
    lines.push_back(oss.str());
  }
  return lines;
}

// System V AMD64 ABI 4-argument register assignment check
struct SysVArgs4 {
  const char* rdi;
  const char* rsi;
  const char* rdx;
  const char* rcx;
};

constexpr SysVArgs4 kDay17aKernelArgs{
    "&config (FrameBufferConfig*)",
    "&memmap (MemoryMap*)",
    "acpi_table (const RSDP*)",
    "volume_image (void*)",
};

}  // namespace ch17_volume

int main() {
  using namespace ch17_volume;

  // 1. Dual-path loading tests (Path A: \fat_disk, Path B: Block I/O + 16 MiB cap)
  const EfiBlockIoMedia qemu_200m{1, true, false, false, false, 512, 0, 409599};
  const auto res_a = SimulateDay17aLoad(true, 10ULL * kMiB, qemu_200m, 64ULL * kMiB);
  assert(res_a.status == EfiStatus::kSuccess);
  assert(res_a.used_fat_disk);
  assert(res_a.loaded_bytes == 10ULL * kMiB);
  assert(!res_a.truncated);
  assert(!IsAvailable(res_a.alloc_memory_type));

  const auto res_b = SimulateDay17aLoad(false, 0, qemu_200m, 64ULL * kMiB);
  assert(res_b.status == EfiStatus::kSuccess);
  assert(!res_b.used_fat_disk);
  assert(res_b.raw_media_bytes == 200ULL * kMiB);
  assert(res_b.loaded_bytes == 16ULL * kMiB);
  assert(res_b.truncated);

  // Small 4 MiB media fits completely
  const EfiBlockIoMedia small_4m{2, true, false, false, false, 512, 0, 8191};
  const auto res_s = SimulateDay17aLoad(false, 0, small_4m, 64ULL * kMiB);
  assert(res_s.status == EfiStatus::kSuccess);
  assert(res_s.raw_media_bytes == 4ULL * kMiB);
  assert(res_s.loaded_bytes == 4ULL * kMiB);
  assert(!res_s.truncated);

  // Out of resources & bad buffer size guards
  const EfiBlockIoMedia odd_bs{3, true, false, false, false, 512, 0, 100};
  const auto res_oor = SimulateDay17aLoad(false, 0, odd_bs, 1024);
  assert(res_oor.status == EfiStatus::kOutOfResources);
  const EfiBlockIoMedia zero_bs{4, true, false, false, false, 0, 0, 100};
  const auto res_bad = SimulateDay17aLoad(false, 0, zero_bs, 64ULL * kMiB);
  assert(res_bad.status == EfiStatus::kBadBufferSize);

  // 2. Pitfall V2: LastBlock 0-origin + 32-bit overflow
  assert(ComputeMediaBytesSafe(512, 8388608ULL) == 4294967808ULL);  // 4 GiB + 512 B
  assert(ComputeMediaBytesBuggy32(512, 8388608U) == 512U);          // Wrapped!

  // 3. Pitfall V3: EFI_FILE_INFO buffer capacity
  assert(CheckFileInfoBufferFits("kernel.elf"));   // 10 chars -> OK
  assert(CheckFileInfoBufferFits("fat_disk"));     // 8 chars -> OK
  assert(CheckFileInfoBufferFits("123456789012")); // 12 chars -> OK (13 w/ NUL)
  assert(!CheckFileInfoBufferFits("very_long_img"));  // 13 chars -> TOO_SMALL

  // 4. Column 17.1: 16 MiB cap coverage over Ch 17.2 200 MiB FAT32 volume
  const auto cov = ComputeFat32Coverage(
      /*total_sectors=*/409600, /*reserved=*/32, /*num_fats=*/2,
      /*fat_size_32=*/1588, /*spc=*/2, /*bps=*/512, kVolumeLoadCapBytes);
  assert(cov.first_data_sector == 3208);
  assert(cov.total_clusters == 203196);
  assert(cov.cap_sectors == 32768);
  assert(cov.loaded_data_sectors == 29560);
  assert(cov.loaded_clusters == 14780);
  assert(cov.coverage_pct > 7.27 && cov.coverage_pct < 7.28);

  // FAT32 minimum cluster count (fatgen103: 65,525 clusters) cannot fit in 16 MiB
  constexpr uint64_t kFat32MinDataBytes = 65525ULL * 512ULL;  // S_c = 1
  static_assert(kFat32MinDataBytes > kVolumeLoadCapBytes);

  // 5. Exact 5b6c38c 256-byte hex dump verification
  const auto prefix = BuildDemoBootSectorPrefix();
  const auto dump = FormatDay17aHexDump(prefix.data());
  assert(dump.size() == 16);
  assert(dump[0].starts_with("0000: eb 58 90 6d 6b 66 73 2e  66 61 74 00 02 02 20 00"));
  assert(dump[4].starts_with("0040: 80 00 29 b3 ed 23 23 4d  49 4b 41 4e 20 4f 53 20"));

  // 6. Print structured verification report
  std::cout << "=== Chapter 17.4 Volume Loading (osbook_day17a + Column 17.1) ===\n";
  std::cout << "[Path A] \\fat_disk 10 MiB  -> loaded=" << res_a.loaded_bytes
            << " B, truncated=" << res_a.truncated << "\n";
  std::cout << "[Path B] 200 MiB BlockIo   -> raw=" << res_b.raw_media_bytes
            << " B, loaded=" << res_b.loaded_bytes
            << " B (cap 16 MiB), truncated=" << res_b.truncated << "\n";
  std::cout << "[V2] 4GiB+512B overflow: safe=" << ComputeMediaBytesSafe(512, 8388608ULL)
            << " vs buggy32=" << ComputeMediaBytesBuggy32(512, 8388608U) << "\n";
  std::cout << "[Col 17.1] 200 MiB FAT32 (-s 2): FirstDataSector=" << cov.first_data_sector
            << ", loaded_clusters=" << cov.loaded_clusters << "/" << cov.total_clusters
            << " (" << std::fixed << std::setprecision(3) << cov.coverage_pct << "%)\n";
  std::cout << "[ABI] 4th arg volume_image -> RCX (" << kDay17aKernelArgs.rcx << ")\n";
  std::cout << "[MemMap] IsAvailable(kEfiLoaderData)="
            << IsAvailable(MemoryType::kEfiLoaderData) << " (protected)\n";
  std::cout << "[5b6c38c] First 6 lines of 256-byte Volume Image dump:\n";
  for (size_t i = 0; i < 6; ++i) {
    std::cout << "  " << dump[i] << "\n";
  }
  std::cout << "ALL CH17.4 C++20 ASSERTIONS PASSED!\n";
  return 0;
}
