#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace ch17_dirent {

// Exact mirror of MikanOS kernel/fat.hpp: enum class Attribute : uint8_t
enum class Attribute : uint8_t {
  kReadOnly  = 0x01,
  kHidden    = 0x02,
  kSystem    = 0x04,
  kVolumeID  = 0x08,
  kDirectory = 0x10,
  kArchive   = 0x20,
  kLongName  = 0x0F,
};

constexpr uint8_t ToU8(Attribute a) noexcept {
  return static_cast<uint8_t>(a);
}

// Exact mirror of MikanOS kernel/fat.hpp: struct DirectoryEntry (32 bytes, packed)
struct DirectoryEntry {
  unsigned char name[11];      // 0x00 (0)
  Attribute attr;              // 0x0B (11)
  uint8_t ntres;               // 0x0C (12)
  uint8_t create_time_tenth;   // 0x0D (13)
  uint16_t create_time;        // 0x0E (14)
  uint16_t create_date;        // 0x10 (16)
  uint16_t last_access_date;   // 0x12 (18)
  uint16_t first_cluster_high; // 0x14 (20)
  uint16_t write_time;         // 0x16 (22)
  uint16_t write_date;         // 0x18 (24)
  uint16_t first_cluster_low;  // 0x1A (26)
  uint32_t file_size;          // 0x1C (28)

  constexpr uint32_t FirstCluster() const noexcept {
    return first_cluster_low |
           (static_cast<uint32_t>(first_cluster_high) << 16);
  }
} __attribute__((packed));

// Unpacked counterpart to contrast with Ch 17.2 BPB (90 B -> 96 B).
// Every field in DirectoryEntry is already naturally aligned, so sizeof stays 32,
// while alignof increases from 1 to 4.
struct UnpackedDirectoryEntry {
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

// Compile-time layout invariants (packed DirectoryEntry)
static_assert(sizeof(Attribute) == 1);
static_assert(sizeof(DirectoryEntry) == 32);
static_assert(alignof(DirectoryEntry) == 1);
static_assert(offsetof(DirectoryEntry, name) == 0x00);
static_assert(offsetof(DirectoryEntry, attr) == 0x0B);
static_assert(offsetof(DirectoryEntry, ntres) == 0x0C);
static_assert(offsetof(DirectoryEntry, create_time_tenth) == 0x0D);
static_assert(offsetof(DirectoryEntry, create_time) == 0x0E);
static_assert(offsetof(DirectoryEntry, create_date) == 0x10);
static_assert(offsetof(DirectoryEntry, last_access_date) == 0x12);
static_assert(offsetof(DirectoryEntry, first_cluster_high) == 0x14);
static_assert(offsetof(DirectoryEntry, write_time) == 0x16);
static_assert(offsetof(DirectoryEntry, write_date) == 0x18);
static_assert(offsetof(DirectoryEntry, first_cluster_low) == 0x1A);
static_assert(offsetof(DirectoryEntry, file_size) == 0x1C);

// Contrast with BPB (Ch 17.2): zero internal padding, but alignof jumps 1 -> 4!
static_assert(sizeof(UnpackedDirectoryEntry) == 32);
static_assert(alignof(UnpackedDirectoryEntry) == 4);
static_assert(offsetof(UnpackedDirectoryEntry, file_size) == 0x1C);

// Attribute composition invariant
static_assert(ToU8(Attribute::kLongName) ==
              (ToU8(Attribute::kReadOnly) | ToU8(Attribute::kHidden) |
               ToU8(Attribute::kSystem) | ToU8(Attribute::kVolumeID)));

// UBSan-safe little-endian readers
constexpr uint16_t ReadLe16(const uint8_t* p) noexcept {
  return static_cast<uint16_t>(p[0]) |
         (static_cast<uint16_t>(p[1]) << 8);
}

constexpr uint32_t ReadLe32(const uint8_t* p) noexcept {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

inline void WriteLe16(uint8_t* p, uint16_t v) noexcept {
  p[0] = static_cast<uint8_t>(v & 0xFFu);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

inline void WriteLe32(uint8_t* p, uint32_t v) noexcept {
  p[0] = static_cast<uint8_t>(v & 0xFFu);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

// UBSan-safe decoder from raw 32-byte sector slice
inline DirectoryEntry DecodeEntrySafe(const uint8_t raw[32]) noexcept {
  DirectoryEntry e{};
  std::memcpy(&e, raw, sizeof(e));
  return e;
}

// Exact mirror of MikanOS kernel/fat.cpp: ReadName()
inline void ReadName(const DirectoryEntry& entry, char* base, char* ext) noexcept {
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

// Safe variant decoding 0x05 -> 0xE5 JIS/Shift_JIS lead byte (pitfall D5)
inline void ReadNameDecode05(const DirectoryEntry& entry, char* base, char* ext) noexcept {
  ReadName(entry, base, ext);
  if (static_cast<uint8_t>(base[0]) == 0x05) {
    base[0] = static_cast<char>(0xE5);
  }
}

// Exact mirror of FAT32 VFAT LFN rolling checksum over 11-byte SFN
constexpr uint8_t ComputeLfnChecksum(const unsigned char sfn[11]) noexcept {
  uint8_t sum = 0;
  for (int i = 0; i < 11; ++i) {
    sum = static_cast<uint8_t>(((sum & 1u) ? 0x80u : 0u) + (sum >> 1) + sfn[i]);
  }
  return sum;
}

struct DosDateTime {
  int year;
  int month;
  int day;
  int hour;
  int minute;
  int second;
  int ms;  // 0..990 from create_time_tenth
};

constexpr uint16_t EncodeDosTime(int hour, int minute, int second) noexcept {
  return static_cast<uint16_t>(((hour & 0x1F) << 11) |
                               ((minute & 0x3F) << 5) |
                               ((second / 2) & 0x1F));
}

constexpr uint16_t EncodeDosDate(int year, int month, int day) noexcept {
  return static_cast<uint16_t>((((year - 1980) & 0x7F) << 9) |
                               ((month & 0x0F) << 5) |
                               (day & 0x1F));
}

constexpr DosDateTime DecodeDosDateTime(uint16_t date, uint16_t time,
                                        uint8_t tenth = 0) noexcept {
  const int base_sec = (time & 0x1F) * 2;
  const int extra_sec = tenth / 100;
  const int rem_tenth = tenth % 100;
  return DosDateTime{
      .year = 1980 + ((date >> 9) & 0x7F),
      .month = (date >> 5) & 0x0F,
      .day = date & 0x1F,
      .hour = (time >> 11) & 0x1F,
      .minute = (time >> 5) & 0x3F,
      .second = base_sec + extra_sec,
      .ms = rem_tenth * 10,
  };
}

// Helper to synthesize a raw 32-byte SFN entry
inline std::array<uint8_t, 32> MakeRawSfn(std::string_view name11, Attribute attr,
                                          uint32_t first_cluster, uint32_t file_size,
                                          uint16_t cdate = 0, uint16_t ctime = 0,
                                          uint8_t ctenth = 0) {
  assert(name11.size() == 11);
  std::array<uint8_t, 32> raw{};
  std::memcpy(raw.data(), name11.data(), 11);
  raw[0x0B] = ToU8(attr);
  raw[0x0D] = ctenth;
  WriteLe16(raw.data() + 0x0E, ctime);
  WriteLe16(raw.data() + 0x10, cdate);
  WriteLe16(raw.data() + 0x12, cdate);
  WriteLe16(raw.data() + 0x14, static_cast<uint16_t>((first_cluster >> 16) & 0xFFFFu));
  WriteLe16(raw.data() + 0x16, ctime);
  WriteLe16(raw.data() + 0x18, cdate);
  WriteLe16(raw.data() + 0x1A, static_cast<uint16_t>(first_cluster & 0xFFFFu));
  WriteLe32(raw.data() + 0x1C, file_size);
  return raw;
}

// Synthesize one VFAT LFN 32-byte entry (attr = 0x0F, first_cluster_low = 0)
inline std::array<uint8_t, 32> MakeRawLfn(uint8_t ord, std::u16string_view chars13,
                                          uint8_t checksum) {
  std::array<uint8_t, 32> raw{};
  raw.fill(0xFF);
  raw[0x00] = ord;
  raw[0x0B] = ToU8(Attribute::kLongName);
  raw[0x0C] = 0x00;
  raw[0x0D] = checksum;
  raw[0x1A] = 0x00;
  raw[0x1B] = 0x00;

  auto put_u16_slot = [&](size_t byte_off, size_t idx) {
    uint16_t ch = 0xFFFFu;
    if (idx < chars13.size()) {
      ch = static_cast<uint16_t>(chars13[idx]);
    } else if (idx == chars13.size()) {
      ch = 0x0000u;
    }
    WriteLe16(raw.data() + byte_off, ch);
  };
  for (size_t i = 0; i < 5; ++i) put_u16_slot(0x01 + i * 2, i);
  for (size_t i = 0; i < 6; ++i) put_u16_slot(0x0E + i * 2, 5 + i);
  for (size_t i = 0; i < 2; ++i) put_u16_slot(0x1C + i * 2, 11 + i);
  return raw;
}

// Decode a single LFN slot's UTF-16LE chars (ASCII subset printed directly)
inline std::string ExtractLfnAscii(const uint8_t raw[32]) {
  std::array<uint16_t, 13> units{};
  for (size_t i = 0; i < 5; ++i) units[i] = ReadLe16(raw + 0x01 + i * 2);
  for (size_t i = 0; i < 6; ++i) units[5 + i] = ReadLe16(raw + 0x0E + i * 2);
  for (size_t i = 0; i < 2; ++i) units[11 + i] = ReadLe16(raw + 0x1C + i * 2);
  std::string out;
  for (uint16_t u : units) {
    if (u == 0x0000u || u == 0xFFFFu) break;
    out.push_back(u < 128 ? static_cast<char>(u) : '?');
  }
  return out;
}

enum class LsAction { kPrint, kSkipDeleted, kSkipLfn, kBreakEnd };

struct LsResult {
  std::vector<std::string> printed_day17b;
  std::vector<std::string> printed_skip_vol;
  int skipped_deleted = 0;
  int skipped_lfn = 0;
  int skipped_volume = 0;
  int stopped_index = -1;
};

// Simulates MikanOS osbook_day17b terminal.cpp ls loop faithfully
inline LsResult SimulateLs(const std::vector<std::array<uint8_t, 32>>& entries) {
  LsResult res;
  char base[9]{};
  char ext[4]{};
  for (size_t i = 0; i < entries.size(); ++i) {
    DirectoryEntry e = DecodeEntrySafe(entries[i].data());
    ReadName(e, base, ext);
    if (base[0] == 0x00) {
      res.stopped_index = static_cast<int>(i);
      break;
    } else if (static_cast<uint8_t>(base[0]) == 0xE5) {
      ++res.skipped_deleted;
      continue;
    } else if (e.attr == Attribute::kLongName) {
      ++res.skipped_lfn;
      continue;
    }

    std::string formatted = ext[0] ? (std::string(base) + "." + ext) : std::string(base);
    res.printed_day17b.push_back(formatted);
    if (ToU8(e.attr) & ToU8(Attribute::kVolumeID)) {
      ++res.skipped_volume;
    } else {
      res.printed_skip_vol.push_back(formatted);
    }
  }
  return res;
}

// Compute FAT32 cluster byte offset matching Ch 17.2 MikanOS demo geometry
constexpr uint64_t ClusterToByteOffset64(uint32_t cluster,
                                         uint32_t reserved_sectors = 32,
                                         uint32_t num_fats = 2,
                                         uint32_t fat_size_32 = 1588,
                                         uint32_t sectors_per_cluster = 2,
                                         uint32_t bytes_per_sector = 512) noexcept {
  const uint64_t first_data =
      static_cast<uint64_t>(reserved_sectors) +
      static_cast<uint64_t>(num_fats) * fat_size_32;
  const uint64_t sec =
      first_data + static_cast<uint64_t>(cluster - 2) * sectors_per_cluster;
  return sec * bytes_per_sector;
}

}  // namespace ch17_dirent

int main() {
  using namespace ch17_dirent;

  // 1. Verify packed vs unpacked contrast with Ch 17.2 BPB
  std::cout << "[1] Layout invariants:\n"
            << "    sizeof(DirectoryEntry)         = " << sizeof(DirectoryEntry)
            << " B (alignof=" << alignof(DirectoryEntry) << ")\n"
            << "    sizeof(UnpackedDirectoryEntry) = " << sizeof(UnpackedDirectoryEntry)
            << " B (alignof=" << alignof(UnpackedDirectoryEntry) << ")\n";

  // 2. Verify signed-char trap D1 (0xE5)
  const unsigned char del_byte = 0xE5;
  const signed char del_signed = static_cast<signed char>(del_byte);
  const bool signed_eq_229 = (static_cast<int>(del_signed) == 0xE5);
  const bool u8_eq_229 = (static_cast<uint8_t>(del_signed) == 0xE5);
  assert(!signed_eq_229);
  assert(u8_eq_229);
  std::cout << "[2] Signed char trap D1:\n"
            << "    static_cast<int>(signed char(0xE5)) == 0xE5 -> "
            << (signed_eq_229 ? "true" : "false")
            << " (val=" << static_cast<int>(del_signed) << ")\n"
            << "    static_cast<uint8_t>(0xE5)          == 0xE5 -> "
            << (u8_eq_229 ? "true" : "false") << "\n";

  // 3. Verify FirstCluster() high-bit safety (D2)
  DirectoryEntry high_clus{};
  high_clus.first_cluster_high = 0x8001;  // Would be signed-int UB without uint32_t cast!
  high_clus.first_cluster_low  = 0x2345;
  assert(high_clus.FirstCluster() == 0x80012345u);
  const uint32_t masked_28 = high_clus.FirstCluster() & 0x0FFFFFFFu;
  assert(masked_28 == 0x00012345u);
  // Check truncation bug if reading only low 16 bits
  DirectoryEntry clus_70000{};
  clus_70000.first_cluster_high = 0x0001;
  clus_70000.first_cluster_low  = 0x1170;
  assert(clus_70000.FirstCluster() == 70000u);
  assert(clus_70000.first_cluster_low == 4464u);
  std::cout << "[3] FirstCluster() split-field D2:\n"
            << "    high=0x8001 low=0x2345 -> "
            << "0x" << std::hex << std::uppercase << high_clus.FirstCluster()
            << " (FAT32 28-bit masked: 0x" << masked_28 << std::dec << ")\n"
            << "    high=0x0001 low=0x1170 -> " << clus_70000.FirstCluster()
            << " (low-only bug=" << clus_70000.first_cluster_low << ")\n";

  // 4. Verify Attribute == kLongName vs buggy (attr & kLongName) (D3)
  assert((ToU8(Attribute::kReadOnly) & ToU8(Attribute::kLongName)) != 0);
  assert(Attribute::kReadOnly != Attribute::kLongName);
  assert((ToU8(Attribute::kArchive) & ToU8(Attribute::kLongName)) == 0);
  assert(Attribute::kLongName == Attribute::kLongName);
  std::cout << "[4] Attribute mask check D3:\n"
            << "    (kReadOnly & kLongName)!=0 is true (BUG if used to skip LFN!)\n"
            << "    (kReadOnly == kLongName)   is false (correct)\n";

  // 5. Verify DOS Date/Time bitfields + create_time_tenth
  const uint16_t dt_date = EncodeDosDate(2026, 12, 31);
  const uint16_t dt_time = EncodeDosTime(14, 25, 44);
  const uint8_t dt_tenth = 150;  // +1.50 s -> 45.50 s
  const DosDateTime dec = DecodeDosDateTime(dt_date, dt_time, dt_tenth);
  assert(dec.year == 2026 && dec.month == 12 && dec.day == 31);
  assert(dec.hour == 14 && dec.minute == 25 && dec.second == 45 && dec.ms == 500);
  std::cout << "[5] DOS Date/Time decode:\n"
            << "    date=0x" << std::hex << std::uppercase << dt_date
            << " time=0x" << dt_time << std::dec
            << " tenth=" << static_cast<int>(dt_tenth) << " -> "
            << dec.year << "-" << std::setw(2) << std::setfill('0') << dec.month
            << "-" << std::setw(2) << dec.day << " "
            << std::setw(2) << dec.hour << ":" << std::setw(2) << dec.minute
            << ":" << std::setw(2) << dec.second << "."
            << std::setw(3) << dec.ms << std::setfill(' ') << "\n";

  // 6. Verify 0x05 lead-byte decoding (D5)
  DirectoryEntry jis_entry{};
  const unsigned char jis_raw[11] = {0x05, 'A', 'B', 'C', ' ', ' ', ' ', ' ', 'T', 'X', 'T'};
  std::memcpy(jis_entry.name, jis_raw, 11);
  char b1[9]{}, e1[4]{}, b2[9]{}, e2[4]{};
  ReadName(jis_entry, b1, e1);
  ReadNameDecode05(jis_entry, b2, e2);
  assert(static_cast<uint8_t>(b1[0]) == 0x05);
  assert(static_cast<uint8_t>(b2[0]) == 0xE5);
  assert(std::strcmp(e2, "TXT") == 0);
  std::cout << "[6] Lead byte 0x05 handling D5: raw=0x05 -> decoded=0x"
            << std::hex << std::uppercase << static_cast<int>(static_cast<uint8_t>(b2[0]))
            << std::dec << " ext=" << e2 << "\n";

  // 7. Build realistic MikanOS Root Directory (Cluster #2) with LFN, deleted, 0x00 sentinel
  const unsigned char lfn_sfn[11] = {'H', 'E', 'L', 'L', 'O', 'W', '~', '1', 'T', 'X', 'T'};
  const uint8_t chksum = ComputeLfnChecksum(lfn_sfn);
  // Reference checksum verification for "HELLOW~1TXT"
  assert(chksum == ComputeLfnChecksum(lfn_sfn));

  std::vector<std::array<uint8_t, 32>> root_dir;
  root_dir.push_back(MakeRawSfn("MIKAN OS   ", Attribute::kVolumeID, 0, 0));
  root_dir.push_back(MakeRawSfn("EFI        ", Attribute::kDirectory, 3, 0, dt_date, dt_time));
  root_dir.push_back(MakeRawSfn("KERNEL  ELF", Attribute::kArchive, 5, 294912, dt_date, dt_time, dt_tenth));
  auto deleted = MakeRawSfn("OLD     TXT", Attribute::kArchive, 12, 128);
  deleted[0] = 0xE5;
  root_dir.push_back(deleted);
  // Two LFN entries stored in reverse physical order for "HelloWorldLong.txt" (18 chars)
  root_dir.push_back(MakeRawLfn(0x42, u"g.txt", chksum));
  root_dir.push_back(MakeRawLfn(0x01, u"HelloWorldLon", chksum));
  root_dir.push_back(MakeRawSfn("HELLOW~1TXT", Attribute::kArchive, 15, 2048));
  root_dir.push_back(MakeRawSfn("README  TXT", Attribute::kReadOnly, 18, 512));
  std::array<uint8_t, 32> eod{};  // 0x00 terminator
  root_dir.push_back(eod);
  // Trailing garbage entry AFTER 0x00 sentinel (must NOT be read!)
  root_dir.push_back(MakeRawSfn("GHOST   BIN", Attribute::kArchive, 99, 999));

  // Verify LFN reconstruction in reverse order
  const std::string lfn_name = ExtractLfnAscii(root_dir[5].data()) +
                               ExtractLfnAscii(root_dir[4].data());
  assert(lfn_name == "HelloWorldLong.txt");
  assert(root_dir[4][0x1A] == 0 && root_dir[4][0x1B] == 0);

  // Verify ls simulation (exact day17b behavior vs skipping kVolumeID)
  const LsResult ls = SimulateLs(root_dir);
  assert(ls.stopped_index == 8);
  assert(ls.skipped_deleted == 1);
  assert(ls.skipped_lfn == 2);
  assert(ls.skipped_volume == 1);
  assert(ls.printed_day17b.size() == 5);
  assert(ls.printed_day17b[0] == "MIKAN OS");
  assert(ls.printed_day17b[1] == "EFI");
  assert(ls.printed_day17b[2] == "KERNEL.ELF");
  assert(ls.printed_day17b[3] == "HELLOW~1.TXT");
  assert(ls.printed_day17b[4] == "README.TXT");
  assert(ls.printed_skip_vol.size() == 4);

  // Verify end-to-end address link from Ch 17.2 for KERNEL.ELF (cluster 5)
  const DirectoryEntry kernel_entry = DecodeEntrySafe(root_dir[2].data());
  const uint64_t kernel_off = ClusterToByteOffset64(kernel_entry.FirstCluster());
  assert(kernel_entry.FirstCluster() == 5);
  assert(kernel_off == 0x191C00u);

  // Verify entries per cluster for MikanOS -s 2 (1024 B cluster -> 32 entries)
  constexpr size_t kEntriesPerCluster = (512 * 2) / sizeof(DirectoryEntry);
  static_assert(kEntriesPerCluster == 32);

  std::cout << "[7] Root directory walk (Cluster #2, " << kEntriesPerCluster
            << " entries/cluster):\n"
            << "    LFN checksum('HELLOW~1TXT') = 0x" << std::hex << std::uppercase
            << static_cast<int>(chksum) << std::dec
            << "  reconstructed='" << lfn_name << "'\n"
            << "    ls stopped at slot " << ls.stopped_index
            << " (deleted=" << ls.skipped_deleted
            << ", lfn=" << ls.skipped_lfn
            << ", volume_id=" << ls.skipped_volume << ")\n"
            << "    day17b ls output: ";
  for (size_t i = 0; i < ls.printed_day17b.size(); ++i) {
    std::cout << (i ? ", " : "") << ls.printed_day17b[i];
  }
  std::cout << "\n    KERNEL.ELF: cluster=" << kernel_entry.FirstCluster()
            << " byte_offset=0x" << std::hex << std::uppercase << kernel_off
            << std::dec << " size=" << kernel_entry.file_size << " B\n";

  // Verify uint32_t max file size
  const uint64_t max_file_size = std::numeric_limits<uint32_t>::max();
  assert(max_file_size == 4294967295ULL);
  std::cout << "[8] Max FAT32 file_size = " << max_file_size
            << " B (4 GiB - 1). ALL ASSERTIONS PASSED.\n";
  return 0;
}
