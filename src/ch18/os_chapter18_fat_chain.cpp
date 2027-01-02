#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace ch18_fat_chain {

// Exact mirror of MikanOS osbook_day18a: kernel/fat.hpp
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

inline constexpr unsigned long kEndOfClusterchain = 0x0ffffffflu;
inline constexpr uint32_t kFat32EntryMask = 0x0fffffffu;
inline constexpr uint32_t kFat32EocMin = 0x0ffffff8u;

inline BPB* boot_volume_image = nullptr;
inline unsigned long bytes_per_cluster = 0;

inline void Initialize(void* volume_image) {
  boot_volume_image = reinterpret_cast<BPB*>(volume_image);
  bytes_per_cluster =
      static_cast<unsigned long>(boot_volume_image->bytes_per_sector) *
      boot_volume_image->sectors_per_cluster;
}

inline uint32_t* GetFatTable() {
  const uintptr_t fat_offset =
      static_cast<uintptr_t>(boot_volume_image->reserved_sector_count) *
      boot_volume_image->bytes_per_sector;
  return reinterpret_cast<uint32_t*>(
      reinterpret_cast<uintptr_t>(boot_volume_image) + fat_offset);
}

inline uintptr_t GetClusterAddr(unsigned long cluster) {
  const unsigned long sector_num =
      static_cast<unsigned long>(boot_volume_image->reserved_sector_count) +
      static_cast<unsigned long>(boot_volume_image->num_fats) *
          boot_volume_image->fat_size_32 +
      (cluster - 2UL) * boot_volume_image->sectors_per_cluster;
  const uintptr_t offset =
      static_cast<uintptr_t>(sector_num) * boot_volume_image->bytes_per_sector;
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

// Mirrors osbook_day18a NextCluster (without 28-bit mask -> reproduces C1).
inline unsigned long NextClusterDay18a(unsigned long cluster) {
  uint32_t* fat = GetFatTable();
  uint32_t next = fat[cluster];
  if (next >= kFat32EocMin) {
    return kEndOfClusterchain;
  }
  return next;
}

// Safe FAT32 NextCluster per fatgen103: masks reserved upper 4 bits.
inline unsigned long NextClusterSafe(unsigned long cluster,
                                     unsigned long total_fat_entries) {
  if (cluster < 2 || cluster >= total_fat_entries) {
    return kEndOfClusterchain;
  }
  uint32_t* fat = GetFatTable();
  uint32_t next = fat[cluster] & kFat32EntryMask;
  if (next >= kFat32EocMin) {
    return kEndOfClusterchain;
  }
  return next;
}

// Safe NameIsEqual (unsigned char cast for std::toupper, strict 8.3 check).
inline bool NameIsEqual(const DirectoryEntry& entry, const char* name) {
  if (!name) {
    return false;
  }
  unsigned char name83[11];
  std::memset(name83, 0x20, sizeof(name83));

  std::size_t i = 0;
  std::size_t i83 = 0;
  for (; name[i] != 0 && i83 < sizeof(name83); ++i, ++i83) {
    if (name[i] == '.') {
      i83 = 7;
      continue;
    }
    name83[i83] = static_cast<unsigned char>(
        std::toupper(static_cast<unsigned char>(name[i])));
  }

  return std::memcmp(entry.name, name83, sizeof(name83)) == 0;
}

// Mirrors osbook_day18a FindFile (multi-cluster traversal).
inline DirectoryEntry* FindFileDay18a(const char* name,
                                      unsigned long directory_cluster = 0) {
  if (directory_cluster == 0) {
    directory_cluster = boot_volume_image->root_cluster;
  }

  while (directory_cluster != kEndOfClusterchain) {
    auto* dir = GetSectorByCluster<DirectoryEntry>(directory_cluster);
    const std::size_t count = bytes_per_cluster / sizeof(DirectoryEntry);
    for (std::size_t i = 0; i < count; ++i) {
      if (NameIsEqual(dir[i], name)) {
        return &dir[i];
      }
    }
    directory_cluster = NextClusterDay18a(directory_cluster);
  }
  return nullptr;
}

struct FindResult {
  DirectoryEntry* entry = nullptr;
  std::size_t clusters_visited = 0;
  std::size_t slots_scanned = 0;
  bool stopped_on_end_marker = false;
  bool cycle_detected = false;
};

inline FindResult FindFileSafe(const char* name,
                               unsigned long total_fat_entries,
                               unsigned long directory_cluster = 0) {
  FindResult res;
  if (!name || name[0] == '\0') {
    return res;
  }
  if (directory_cluster == 0) {
    directory_cluster = boot_volume_image->root_cluster;
  }

  std::set<unsigned long> visited;
  while (directory_cluster != 0 && directory_cluster != kEndOfClusterchain) {
    if (!visited.insert(directory_cluster).second) {
      res.cycle_detected = true;
      break;
    }
    ++res.clusters_visited;
    auto* dir = GetSectorByCluster<DirectoryEntry>(directory_cluster);
    const std::size_t count = bytes_per_cluster / sizeof(DirectoryEntry);
    for (std::size_t i = 0; i < count; ++i) {
      ++res.slots_scanned;
      if (dir[i].name[0] == 0x00) {
        res.stopped_on_end_marker = true;
        return res;
      }
      if (static_cast<uint8_t>(dir[i].name[0]) == 0xE5 ||
          dir[i].attr == Attribute::kLongName) {
        continue;
      }
      if (NameIsEqual(dir[i], name)) {
        res.entry = &dir[i];
        return res;
      }
    }
    directory_cluster = NextClusterSafe(directory_cluster, total_fat_entries);
  }
  return res;
}

}  // namespace fat

// Compile-time invariants matching osbook_day18a
static_assert(sizeof(fat::BPB) == 90);
static_assert(sizeof(fat::DirectoryEntry) == 32);
static_assert(fat::kEndOfClusterchain == 0x0ffffffflu);
static_assert(fat::kFat32EntryMask == 0x0fffffffu);
static_assert(fat::kFat32EocMin == 0x0ffffff8u);
// C3: sprintf(s, "no such file: %s\n", first_arg) into char s[64]
static_assert(sizeof("no such file: \n") == 16);  // 14 + 1 + 1 (incl. '\0')
static_assert(64 - 16 == 48);  // max safe filename length without truncation/overflow
static_assert(128 - 4 - 1 == 123);  // max first_arg length in kLineMax=128 ("cat ")

inline fat::DirectoryEntry MakeEntry(const char raw_name11[11],
                                     fat::Attribute attr,
                                     uint32_t first_cluster,
                                     uint32_t file_size) {
  fat::DirectoryEntry e{};
  std::memcpy(e.name, raw_name11, 11);
  e.attr = attr;
  e.first_cluster_high = static_cast<uint16_t>((first_cluster >> 16) & 0xFFFFu);
  e.first_cluster_low = static_cast<uint16_t>(first_cluster & 0xFFFFu);
  e.file_size = file_size;
  return e;
}

struct CatResult {
  std::string output;
  std::vector<unsigned long> chain;
  std::size_t bytes_read = 0;
  std::size_t print_char_calls = 0;
  std::size_t draw_cursor_calls = 0;
  bool cycle_detected = false;
  bool null_arg_blocked = false;
};

inline CatResult SimulateCat(const char* first_arg,
                             unsigned long total_fat_entries,
                             bool safe_mode = true) {
  CatResult res;
  if (!first_arg) {
    res.null_arg_blocked = true;
    return res;
  }

  fat::DirectoryEntry* file_entry = nullptr;
  if (safe_mode) {
    file_entry = fat::FindFileSafe(first_arg, total_fat_entries).entry;
  } else {
    file_entry = fat::FindFileDay18a(first_arg);
  }

  if (!file_entry) {
    char s[64];
    std::snprintf(s, sizeof(s), "no such file: %s\n", first_arg);
    res.output = s;
    res.draw_cursor_calls = 2;  // Print(const char*) wraps once
    return res;
  }

  unsigned long cluster = file_entry->FirstCluster();
  uint32_t remain_bytes = file_entry->file_size;
  res.draw_cursor_calls = 2;  // DrawCursor(false) ... DrawCursor(true)
  std::set<unsigned long> visited;

  while (cluster != 0 && cluster != fat::kEndOfClusterchain) {
    if (safe_mode && !visited.insert(cluster).second) {
      res.cycle_detected = true;
      break;
    }
    res.chain.push_back(cluster);
    const char* p = fat::GetSectorByCluster<char>(cluster);
    std::size_t i = 0;
    for (; i < fat::bytes_per_cluster && i < remain_bytes; ++i) {
      res.output.push_back(*p);
      ++res.print_char_calls;
      ++p;
    }
    res.bytes_read += i;
    remain_bytes -= static_cast<uint32_t>(i);
    cluster = safe_mode ? fat::NextClusterSafe(cluster, total_fat_entries)
                        : fat::NextClusterDay18a(cluster);
  }
  return res;
}

inline std::vector<unsigned long> TraceChain(unsigned long start_cluster,
                                             unsigned long total_fat_entries,
                                             bool mask_upper_4bits,
                                             bool* cycle_out = nullptr) {
  std::vector<unsigned long> chain;
  std::set<unsigned long> visited;
  unsigned long c = start_cluster;
  if (cycle_out) *cycle_out = false;
  while (c != 0 && c != fat::kEndOfClusterchain) {
    if (!visited.insert(c).second) {
      if (cycle_out) *cycle_out = true;
      break;
    }
    chain.push_back(c);
    c = mask_upper_4bits ? fat::NextClusterSafe(c, total_fat_entries)
                         : fat::NextClusterDay18a(c);
    if (chain.size() > total_fat_entries) {
      if (cycle_out) *cycle_out = true;
      break;
    }
  }
  return chain;
}

void RunAllTests() {
  // Compact synthetic FAT32 volume:
  // bps=512, spc=2 (1024 B/cluster), reserved=2, num_fats=1, fat_size_32=1 (128 entries)
  constexpr uint16_t kBps = 512;
  constexpr uint8_t kSpc = 2;
  constexpr uint16_t kRsv = 2;
  constexpr uint8_t kNumFats = 1;
  constexpr uint32_t kFatSz = 1;
  constexpr unsigned long kTotalFatEntries = (kFatSz * kBps) / sizeof(uint32_t);  // 128
  constexpr std::size_t kDataOffset = (kRsv + kNumFats * kFatSz) * kBps;           // 1536
  constexpr std::size_t kClusterBytes = kBps * kSpc;                               // 1024
  constexpr std::size_t kNumClusters = 20;

  std::vector<uint8_t> vol(kDataOffset + kClusterBytes * kNumClusters, 0);
  fat::BPB bpb{};
  std::memcpy(bpb.jump_boot, "\xEB\x58\x90", 3);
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
  assert(fat::bytes_per_cluster == 1024UL);

  uint32_t* fat_tbl = fat::GetFatTable();
  // Standard FAT32 reserved entries 0 & 1
  fat_tbl[0] = 0x0FFFFFF8u;
  fat_tbl[1] = 0x0FFFFFFFu;

  // Test 1: Multi-cluster root directory chain: cluster #2 -> #3 -> EOC
  fat_tbl[2] = 3;
  fat_tbl[3] = 0x0FFFFFFFu;
  auto* dir_c2 = fat::GetSectorByCluster<fat::DirectoryEntry>(2);
  auto* dir_c3 = fat::GetSectorByCluster<fat::DirectoryEntry>(3);
  char namebuf[12];
  for (int i = 0; i < 32; ++i) {
    std::snprintf(namebuf, sizeof(namebuf), "FILE%02d  TXT", i);
    dir_c2[i] = MakeEntry(namebuf, fat::Attribute::kArchive, 19, 10);
  }
  // Place target file in cluster #3 (unreachable in day17b single-cluster ls!)
  dir_c3[0] = MakeEntry("README  TXT", fat::Attribute::kArchive, 5, 0);  // size set below
  dir_c3[1] = MakeEntry("MASKED  TXT", fat::Attribute::kArchive, 10, 12);
  dir_c3[2] = MakeEntry("LOOP    TXT", fat::Attribute::kArchive, 13, 200);
  dir_c3[3] = MakeEntry("EMPTY   TXT", fat::Attribute::kArchive, 0, 0);

  // Test 2: Fragmented 3-cluster file README.TXT: #5 -> #8 -> #6 -> EOC
  const std::string part5(1024, 'A');
  const std::string part8(1024, 'B');
  const std::string part6 = "END-OF-MULTI-CLUSTER-FILE!\n";  // 27 B
  const std::string full_readme = part5 + part8 + part6;
  const uint32_t readme_size = static_cast<uint32_t>(full_readme.size());  // 2075 B
  assert(readme_size == 2075u);
  dir_c3[0].file_size = readme_size;

  std::memcpy(fat::GetSectorByCluster<char>(5), part5.data(), part5.size());
  std::memcpy(fat::GetSectorByCluster<char>(8), part8.data(), part8.size());
  std::memcpy(fat::GetSectorByCluster<char>(6), part6.data(), part6.size());
  fat_tbl[5] = 8;
  fat_tbl[8] = 6;
  fat_tbl[6] = 0x0FFFFFF8u;  // minimum valid EOC value (also verify >= 0x0FFFFFF8)

  // Verify day18a FindFile traverses #2 -> #3 and finds lowercase "readme.txt"
  auto* found_day18a = fat::FindFileDay18a("readme.txt");
  assert(found_day18a == &dir_c3[0]);
  const auto found_safe = fat::FindFileSafe("readme.txt", kTotalFatEntries);
  assert(found_safe.entry == &dir_c3[0]);
  assert(found_safe.clusters_visited == 2);
  assert(found_safe.slots_scanned == 33);

  // Verify cat README.TXT reads fragmented chain #5 -> #8 -> #6 and exact 2075 B
  const CatResult cat_ok = SimulateCat("readme.txt", kTotalFatEntries, true);
  assert(cat_ok.chain == (std::vector<unsigned long>{5, 8, 6}));
  assert(cat_ok.bytes_read == 2075u);
  assert(cat_ok.print_char_calls == 2075u);
  assert(cat_ok.draw_cursor_calls == 2u);
  assert(cat_ok.output == full_readme);

  // Verify empty file (cluster=0, size=0) exits cleanly
  const CatResult cat_empty = SimulateCat("empty.txt", kTotalFatEntries, true);
  assert(cat_empty.chain.empty());
  assert(cat_empty.bytes_read == 0u);
  assert(cat_empty.output.empty());

  // Verify missing file prints exact day18a message
  const CatResult cat_miss = SimulateCat("nope.txt", kTotalFatEntries, true);
  assert(cat_miss.output == "no such file: nope.txt\n");

  // Test 3 (C1): Reserved upper 4 bits set in FAT32 entry!
  // Chain: #10 (1024 B) -> (0x1000000B) #11 (6 B "FAT32!") -> 0x2FFFFFFF (EOC after mask)
  dir_c3[1].file_size = 1030u;
  const std::string masked_p1(1024, 'M');
  const std::string masked_p2 = "FAT32!";
  std::memcpy(fat::GetSectorByCluster<char>(10), masked_p1.data(), masked_p1.size());
  std::memcpy(fat::GetSectorByCluster<char>(11), masked_p2.data(), masked_p2.size());
  fat_tbl[10] = 0x1000000Bu;
  fat_tbl[11] = 0x2FFFFFFFu;
  const unsigned long day18a_next = fat::NextClusterDay18a(10);
  const unsigned long safe_next = fat::NextClusterSafe(10, kTotalFatEntries);
  assert(day18a_next == fat::kEndOfClusterchain);  // BUG: false EOC!
  assert(safe_next == 11UL);
  const CatResult cat_masked_bug = SimulateCat("masked.txt", kTotalFatEntries, false);
  const CatResult cat_masked_ok = SimulateCat("masked.txt", kTotalFatEntries, true);
  assert(cat_masked_bug.bytes_read == 1024u);
  assert(cat_masked_bug.chain == (std::vector<unsigned long>{10}));
  assert(cat_masked_ok.bytes_read == 1030u);
  assert(cat_masked_ok.chain == (std::vector<unsigned long>{10, 11}));
  assert(cat_masked_ok.output == masked_p1 + masked_p2);

  // Test 4 (C1/C5): Corrupt cyclic FAT chain #13 -> #14 -> #13
  fat_tbl[13] = 14;
  fat_tbl[14] = 13;
  bool cycle = false;
  const auto loop_chain = TraceChain(13, kTotalFatEntries, true, &cycle);
  assert(cycle);
  assert(loop_chain == (std::vector<unsigned long>{13, 14}));

  // Test 5 (C2): cat with null first_arg
  const CatResult cat_null = SimulateCat(nullptr, kTotalFatEntries, true);
  assert(cat_null.null_arg_blocked);

  // Test 6 (C4): NameIsEqual edge cases
  assert(fat::NameIsEqual(dir_c3[0], "README.TXT"));
  assert(fat::NameIsEqual(dir_c3[0], "readme.txt"));
  assert(!fat::NameIsEqual(dir_c3[0], "README.TX"));
  // Extension overwrite edge cases:
  // - "1234567890.TXT" hits '.' at i83==10 (< 11), resets i83=7 -> "12345678TXT" (drops "90"!)
  // - "12345678901.TXT" stops at i83==11 before '.' -> "12345678901" (ext overwritten, ".TXT" ignored!)
  fat::DirectoryEntry edge10 = MakeEntry("12345678TXT", fat::Attribute::kArchive, 19, 0);
  assert(fat::NameIsEqual(edge10, "1234567890.TXT"));
  fat::DirectoryEntry edge11 = MakeEntry("12345678901", fat::Attribute::kArchive, 19, 0);
  assert(fat::NameIsEqual(edge11, "12345678901.TXT"));
  // Multi-dot reset edge case: "A.B.C" resets i83=7 twice -> "A       C  "
  fat::DirectoryEntry multidot = MakeEntry("A       C  ", fat::Attribute::kArchive, 19, 0);
  assert(fat::NameIsEqual(multidot, "A.B.C"));

  // Print concise report
  std::cout << "=== Chapter 18.1 FAT Cluster Chain & cat Verification (osbook_day18a) ===\n";
  std::cout << "[OK] Struct & constants: sizeof(BPB)=" << sizeof(fat::BPB)
            << ", sizeof(DirectoryEntry)=" << sizeof(fat::DirectoryEntry)
            << ", kEndOfClusterchain=0x" << std::hex << fat::kEndOfClusterchain
            << ", bytes_per_cluster=" << std::dec << fat::bytes_per_cluster << "\n";
  std::cout << "[OK] Multi-cluster root dir FindFile(\"readme.txt\"): visited "
            << found_safe.clusters_visited << " clusters (#2->#3), scanned "
            << found_safe.slots_scanned << " slots\n";
  std::cout << "[OK] Fragmented cat README.TXT: chain=5->8->6, bytes="
            << cat_ok.bytes_read << "/" << readme_size
            << ", DrawCursor calls=" << cat_ok.draw_cursor_calls << " (vs "
            << (2 * cat_ok.print_char_calls) << " unbatched)\n";
  std::cout << "[OK] C1 28-bit mask: raw=0x" << std::hex << fat_tbl[10]
            << " -> day18a=" << (day18a_next == fat::kEndOfClusterchain ? "FALSE_EOC" : "OK")
            << " (" << std::dec << cat_masked_bug.bytes_read << " B)"
            << " vs safe=#" << safe_next << " (" << cat_masked_ok.bytes_read << " B)\n";
  std::cout << "[OK] C1/C5 cycle detection: chain 13->14->13 halted cleanly (visited="
            << loop_chain.size() << ")\n";
  std::cout << "[OK] C2 null first_arg blocked; C3 max safe filename=48 B (linebuf allows 123 B)\n";
  std::cout << "[OK] C4 NameIsEqual edge cases reproduced (1234567890.TXT->12345678TXT, 12345678901.TXT->12345678901, A.B.C->A       C  )\n";
  std::cout << "ALL CHAPTER 18.1 CHECKS PASSED.\n";
}

}  // namespace ch18_fat_chain

int main() {
  ch18_fat_chain::RunAllTests();
  return 0;
}
