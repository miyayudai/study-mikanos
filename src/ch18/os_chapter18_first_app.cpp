#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace ch18_first_app {

// Exact mirror of MikanOS osbook_day18b: kernel/fat.hpp (abridged)
namespace fat {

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
    return static_cast<uint32_t>(first_cluster_low) |
           (static_cast<uint32_t>(first_cluster_high) << 16);
  }
} __attribute__((packed));

static_assert(sizeof(DirectoryEntry) == 32, "DirectoryEntry must be 32 bytes");

constexpr uint32_t kEndOfClusterchain = 0x0ffffffflu;
constexpr uint32_t kClusterMask28 = 0x0ffffffflu;

}  // namespace fat

// Exact 3-byte output of `nasm -f bin -o onlyhlt onlyhlt.asm`:
//   0x00: F4        hlt
//   0x01: EB FD     jmp short loop  (target = next_rip + rel8 = 3 + (-3) = 0)
constexpr std::array<uint8_t, 3> kOnlyHltBytes = {0xF4, 0xEB, 0xFD};

// Exact paging flags from MikanOS osbook_day18b: kernel/paging.cpp
constexpr uint64_t kPml4Flags = 0x003ULL;  // P=1, R/W=1, U/S=0, XD(bit63)=0
constexpr uint64_t kPdpFlags  = 0x003ULL;  // P=1, R/W=1, U/S=0, XD(bit63)=0
constexpr uint64_t kPdFlags   = 0x083ULL;  // P=1, R/W=1, U/S=0, PS=1 (2MiB), XD=0
constexpr uint64_t kXdBit     = 1ULL << 63;

struct InstructionDecode {
  std::size_t offset;
  std::string hex;
  std::string mnemonic;
  int8_t rel8;
  int64_t target;
};

std::vector<InstructionDecode> DecodeOnlyHlt(const std::vector<uint8_t>& code) {
  std::vector<InstructionDecode> out;
  std::size_t ip = 0;
  while (ip < code.size()) {
    if (code[ip] == 0xF4) {
      out.push_back({ip, "F4", "hlt", 0, static_cast<int64_t>(ip + 1)});
      ip += 1;
    } else if (code[ip] == 0xEB && ip + 1 < code.size()) {
      int8_t rel = 0;
      std::memcpy(&rel, &code[ip + 1], 1);
      const int64_t next_ip = static_cast<int64_t>(ip + 2);
      const int64_t target = next_ip + static_cast<int64_t>(rel);
      char buf[8];
      std::snprintf(buf, sizeof(buf), "EB %02X", code[ip + 1]);
      out.push_back({ip, buf, "jmp short", rel, target});
      ip += 2;
    } else {
      break;
    }
  }
  return out;
}

bool HasElfMagic(const std::vector<uint8_t>& buf) {
  return buf.size() >= 4 && buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F';
}

struct LoadResult {
  bool ok = false;
  std::string status;
  std::vector<uint8_t> file_buf;
  std::vector<uint32_t> clusters_visited;
  uint32_t bytes_copied = 0;
  uint32_t remaining_bytes = 0;
};

class MockFatVolume {
 public:
  explicit MockFatVolume(uint32_t bytes_per_cluster)
      : bytes_per_cluster_(bytes_per_cluster), fat_table_(32, 0) {
    fat_table_[0] = 0x0FFFFFF8u;
    fat_table_[1] = 0x0FFFFFFFu;
  }

  void SetCluster(uint32_t cluster, const std::vector<uint8_t>& data, uint32_t next_entry) {
    if (cluster >= clusters_.size()) {
      clusters_.resize(cluster + 1);
    }
    clusters_[cluster].assign(bytes_per_cluster_, 0);
    const std::size_t n = std::min<std::size_t>(data.size(), bytes_per_cluster_);
    std::memcpy(clusters_[cluster].data(), data.data(), n);
    if (cluster >= fat_table_.size()) {
      fat_table_.resize(cluster + 1, 0);
    }
    fat_table_[cluster] = next_entry;
  }

  uint32_t NextCluster(uint32_t cluster) const {
    if (cluster >= fat_table_.size()) {
      return fat::kEndOfClusterchain;
    }
    uint32_t next = fat_table_[cluster] & fat::kClusterMask28;
    if (next >= 0x0FFFFFF8u) {
      return fat::kEndOfClusterchain;
    }
    return next;
  }

  const std::vector<uint8_t>& ClusterData(uint32_t cluster) const {
    return clusters_.at(cluster);
  }

  uint32_t BytesPerCluster() const { return bytes_per_cluster_; }

 private:
  uint32_t bytes_per_cluster_;
  std::vector<uint32_t> fat_table_;
  std::vector<std::vector<uint8_t>> clusters_;
};

// Simulates MikanOS osbook_day18b Terminal::ExecuteFile(file_entry)
LoadResult LoadForExecuteFile(const MockFatVolume& vol,
                              const fat::DirectoryEntry& entry,
                              bool safe_mode) {
  LoadResult res;
  if (safe_mode && entry.attr == fat::Attribute::kDirectory) {
    res.status = "rejected_directory";
    return res;
  }
  if (safe_mode && entry.file_size == 0) {
    res.status = "rejected_empty_file";
    return res;
  }

  uint32_t cluster = entry.FirstCluster();
  uint32_t remain_bytes = entry.file_size;
  res.file_buf.assign(remain_bytes, 0);
  uint32_t offset = 0;

  while (cluster != 0 && cluster != fat::kEndOfClusterchain) {
    // Guard against cyclic chains in the host verifier
    if (std::find(res.clusters_visited.begin(), res.clusters_visited.end(), cluster) !=
        res.clusters_visited.end()) {
      res.status = "cycle_detected";
      res.remaining_bytes = remain_bytes;
      return res;
    }
    res.clusters_visited.push_back(cluster);
    const uint32_t copy_bytes =
        vol.BytesPerCluster() < remain_bytes ? vol.BytesPerCluster() : remain_bytes;
    if (copy_bytes > 0) {
      const auto& src = vol.ClusterData(cluster);
      std::memcpy(res.file_buf.data() + offset, src.data(), copy_bytes);
      remain_bytes -= copy_bytes;
      offset += copy_bytes;
      res.bytes_copied += copy_bytes;
    }
    cluster = vol.NextCluster(cluster);
  }

  res.remaining_bytes = remain_bytes;
  if (safe_mode && remain_bytes > 0) {
    res.status = "truncated_chain";
    return res;
  }
  if (safe_mode && HasElfMagic(res.file_buf)) {
    res.status = "rejected_elf_in_raw_loader";
    return res;
  }
  res.ok = true;
  res.status = "loaded_raw_binary";
  return res;
}

struct SchedSimResult {
  bool if_enabled;
  bool deadlocked;
  int total_ticks;
  int terminal_hlt_entries;
  int main_task_runs;
  int timer_interrupts;
  uint64_t final_ip;
};

// Safely emulates executing onlyhlt (F4 EB FD) in TaskTerminal under IF=0 vs IF=1
SchedSimResult SimulateOnlyHltScheduling(bool if_enabled, int total_ticks) {
  SchedSimResult r{if_enabled, false, total_ticks, 0, 0, 0, 0};
  const std::vector<uint8_t> code(kOnlyHltBytes.begin(), kOnlyHltBytes.end());
  uint64_t ip = 0;

  for (int tick = 0; tick < total_ticks; ++tick) {
    // TaskTerminal executes at ip
    if (code[ip] == 0xF4) {
      r.terminal_hlt_entries += 1;
      if (!if_enabled) {
        // With IF=0, LAPIC timer interrupt is masked: CPU stays halted forever
        r.deadlocked = true;
        r.final_ip = ip;
        return r;
      }
      // With IF=1, timer interrupt wakes CPU and preempts to TaskMain/GUI
      r.timer_interrupts += 1;
      r.main_task_runs += 1;
      ip = (ip + 1) % code.size();
    }
    // Resume TaskTerminal: EB FD jumps relative -3 back to 0x00
    if (code[ip] == 0xEB) {
      int8_t rel = 0;
      std::memcpy(&rel, &code[ip + 1], 1);
      ip = static_cast<uint64_t>(static_cast<int64_t>(ip + 2) + rel);
    }
  }
  r.final_ip = ip;
  return r;
}

// Demonstrates PIC (onlyhlt relative jump) vs non-PIC (fixed absolute target)
bool CheckPicBehavior(uint64_t base_addr, bool is_pic, uint64_t compiled_base) {
  if (is_pic) {
    // ip=0 (hlt) -> ip=1 (jmp rel8=-3) -> next_ip=3 -> 3 + (-3) = 0
    const uint64_t next_rip = base_addr + 3;
    const int64_t rel8 = -3;
    const uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(next_rip) + rel8);
    return target == base_addr;
  }
  // Hypothetical absolute jump compiled for compiled_base breaks when moved to base_addr
  return compiled_base == base_addr;
}

struct CommandDispatchResult {
  std::string route;
  bool passed_first_arg;
};

CommandDispatchResult SimulateExecuteLine(const std::string& line, bool exists_in_fat) {
  std::string command = line;
  bool has_arg = false;
  const auto sp = line.find(' ');
  if (sp != std::string::npos) {
    command = line.substr(0, sp);
    has_arg = true;
  }
  if (command == "echo" || command == "clear" || command == "lspci" ||
      command == "ls" || command == "cat") {
    return {"builtin:" + command, has_arg};
  }
  if (!command.empty()) {
    if (exists_in_fat) {
      // osbook_day18b calls ExecuteFile(*file_entry) without first_arg!
      return {"execute_file", false};
    }
    return {"no_such_command", false};
  }
  return {"empty", false};
}

}  // namespace ch18_first_app

int main() {
  using namespace ch18_first_app;

  // 1. Verify onlyhlt exact 3-byte machine code (F4 EB FD)
  const std::vector<uint8_t> onlyhlt(kOnlyHltBytes.begin(), kOnlyHltBytes.end());
  const auto decoded = DecodeOnlyHlt(onlyhlt);
  assert(decoded.size() == 2);
  assert(decoded[0].offset == 0 && decoded[0].mnemonic == "hlt");
  assert(decoded[1].offset == 1 && decoded[1].mnemonic == "jmp short");
  assert(decoded[1].rel8 == -3 && decoded[1].target == 0);

  // 2. Verify kernel/paging.cpp flags allow W^X-violating heap execution (XD=0, R/W=1)
  assert((kPml4Flags & kXdBit) == 0 && (kPml4Flags & 0x2ULL) != 0);
  assert((kPdpFlags & kXdBit) == 0 && (kPdpFlags & 0x2ULL) != 0);
  assert((kPdFlags & kXdBit) == 0 && (kPdFlags & 0x80ULL) != 0 && (kPdFlags & 0x2ULL) != 0);
  assert((kPdFlags & 0x4ULL) == 0);  // U/S = 0 (Ring 0 supervisor only)

  // 3. Build mock FAT volume with 1024-byte clusters
  MockFatVolume vol(1024);
  vol.SetCluster(7, onlyhlt, fat::kEndOfClusterchain);

  // Multi-cluster flat payload: 2075 bytes across #5 -> #8 -> #6
  std::vector<uint8_t> multi_app(2075);
  for (std::size_t i = 0; i < multi_app.size(); ++i) {
    multi_app[i] = static_cast<uint8_t>((i * 37u + 13u) & 0xFFu);
  }
  vol.SetCluster(5, std::vector<uint8_t>(multi_app.begin(), multi_app.begin() + 1024), 8);
  vol.SetCluster(8, std::vector<uint8_t>(multi_app.begin() + 1024, multi_app.begin() + 2048), 6);
  vol.SetCluster(6, std::vector<uint8_t>(multi_app.begin() + 2048, multi_app.end()),
                 0x2FFFFFFFu);  // upper 4 bits reserved; masked to EOC

  // ELF magic sample (not supported yet in day18b)
  vol.SetCluster(9, {0x7F, 'E', 'L', 'F', 2, 1, 1, 0}, fat::kEndOfClusterchain);
  // Truncated chain sample: file_size=2048 but only 1 cluster (1024 B)
  vol.SetCluster(10, {0x90, 0x90, 0x90, 0x90}, fat::kEndOfClusterchain);

  // Normal onlyhlt load
  fat::DirectoryEntry e_hlt{};
  std::memcpy(e_hlt.name, "ONLYHLT    ", 11);
  e_hlt.attr = fat::Attribute::kArchive;
  e_hlt.first_cluster_low = 7;
  e_hlt.file_size = 3;
  const auto r_hlt = LoadForExecuteFile(vol, e_hlt, true);
  assert(r_hlt.ok && r_hlt.bytes_copied == 3 && r_hlt.file_buf == onlyhlt);
  assert(r_hlt.clusters_visited.size() == 1 && r_hlt.clusters_visited[0] == 7);

  // Multi-cluster load (#5 -> #8 -> #6)
  fat::DirectoryEntry e_multi{};
  std::memcpy(e_multi.name, "MULTIAPP   ", 11);
  e_multi.attr = fat::Attribute::kArchive;
  e_multi.first_cluster_low = 5;
  e_multi.file_size = 2075;
  const auto r_multi = LoadForExecuteFile(vol, e_multi, true);
  assert(r_multi.ok && r_multi.bytes_copied == 2075 && r_multi.file_buf == multi_app);
  assert((r_multi.clusters_visited == std::vector<uint32_t>{5, 8, 6}));

  // Audit A2: ELF file passed to raw loader
  fat::DirectoryEntry e_elf{};
  std::memcpy(e_elf.name, "RPN        ", 11);
  e_elf.attr = fat::Attribute::kArchive;
  e_elf.first_cluster_low = 9;
  e_elf.file_size = 8;
  assert(LoadForExecuteFile(vol, e_elf, true).status == "rejected_elf_in_raw_loader");
  assert(LoadForExecuteFile(vol, e_elf, false).ok);  // day18b blindly jumps to 0x7F 'E' 'L' 'F'!

  // Audit A3: empty file (file_size == 0)
  fat::DirectoryEntry e_empty{};
  std::memcpy(e_empty.name, "EMPTY      ", 11);
  e_empty.attr = fat::Attribute::kArchive;
  e_empty.first_cluster_low = 0;
  e_empty.file_size = 0;
  assert(LoadForExecuteFile(vol, e_empty, true).status == "rejected_empty_file");

  // Audit A4: directory entry & truncated FAT chain
  fat::DirectoryEntry e_dir{};
  std::memcpy(e_dir.name, "SUBDIR     ", 11);
  e_dir.attr = fat::Attribute::kDirectory;
  e_dir.first_cluster_low = 7;
  e_dir.file_size = 3;
  assert(LoadForExecuteFile(vol, e_dir, true).status == "rejected_directory");

  fat::DirectoryEntry e_trunc{};
  std::memcpy(e_trunc.name, "TRUNC      ", 11);
  e_trunc.attr = fat::Attribute::kArchive;
  e_trunc.first_cluster_low = 10;
  e_trunc.file_size = 2048;
  const auto r_trunc_safe = LoadForExecuteFile(vol, e_trunc, true);
  assert(!r_trunc_safe.ok && r_trunc_safe.status == "truncated_chain" &&
         r_trunc_safe.remaining_bytes == 1024);

  // 4. Audit A1: sti_after_getmsg (IF=0 deadlock vs IF=1 preemptive scheduling)
  const auto sched_bug = SimulateOnlyHltScheduling(false, 5);
  assert(sched_bug.deadlocked && sched_bug.timer_interrupts == 0 && sched_bug.main_task_runs == 0);
  const auto sched_ok = SimulateOnlyHltScheduling(true, 5);
  assert(!sched_ok.deadlocked && sched_ok.timer_interrupts == 5 && sched_ok.main_task_runs == 5);
  assert(sched_ok.final_ip == 0);

  // 5. Audit A5 & A6: ExecuteLine dispatch & PIC vs non-PIC relocation
  const auto d_app = SimulateExecuteLine("onlyhlt foo", true);
  assert(d_app.route == "execute_file" && !d_app.passed_first_arg);
  assert(SimulateExecuteLine("unknown", false).route == "no_such_command");
  assert(SimulateExecuteLine("cat readme.txt", true).route == "builtin:cat");

  assert(CheckPicBehavior(0x00100000ULL, true, 0x00100000ULL));
  assert(CheckPicBehavior(0x01234500ULL, true, 0x00100000ULL));
  assert(CheckPicBehavior(0xFFFF8000FFFF0000ULL, true, 0x00100000ULL));
  assert(!CheckPicBehavior(0x01234500ULL, false, 0x00100000ULL));

  std::cout << "=== Chapter 18.2 First App (osbook_day18b) C++20 Verifier ===\n";
  std::cout << "onlyhlt size        : " << onlyhlt.size() << " bytes (F4 EB FD, nasm -f bin)\n";
  std::cout << "  0x00: " << decoded[0].hex << "    -> " << decoded[0].mnemonic << "\n";
  std::cout << "  0x01: " << decoded[1].hex << " -> " << decoded[1].mnemonic
            << " rel8=" << static_cast<int>(decoded[1].rel8)
            << " target=0x" << std::hex << decoded[1].target << std::dec << "\n";
  std::cout << "paging PD flags     : 0x" << std::hex << kPdFlags << std::dec
            << " (P=1, R/W=1, U/S=0, PS=1, XD=0 -> W^X violated)\n";
  std::cout << "multi-cluster load  : " << r_multi.bytes_copied << " B across #5->#8->#6\n";
  std::cout << "IF=0 (before patch) : deadlocked=" << (sched_bug.deadlocked ? "true" : "false")
            << ", timer_irqs=" << sched_bug.timer_interrupts << "\n";
  std::cout << "IF=1 (sti_after_msg): deadlocked=" << (sched_ok.deadlocked ? "true" : "false")
            << ", timer_irqs=" << sched_ok.timer_interrupts
            << ", main_runs=" << sched_ok.main_task_runs << "\n";
  std::cout << "audit guards        : A1..A6 ALL PASSED\n";
  return 0;
}
