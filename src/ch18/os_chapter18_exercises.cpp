// Chapter 18 Comprehensive Exercises: Applications & Standard Library (18.1-18.4)
// Scope: 18.1 (osbook_day18a), 18.2 (osbook_day18b),
//        18.3 (osbook_day18c), 18.4 (osbook_day18d)
//
// Compile & verify (zero warnings, ASan + UBSan):
//   g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined
//       src/ch18/os_chapter18_exercises.cpp -o build/bin/ch18_os_chapter18_exercises_asan

#include <array>
#include <cassert>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace mikan_ch18_ex {

// =========================================================================
// 18.1: FAT32 Cluster Chains, FindFile, NameIsEqual & cat Cursor Batching
// =========================================================================
constexpr uint32_t kFat32Mask = 0x0FFFFFFFu;
constexpr uint32_t kFat32EocMin = 0x0FFFFFF8u;
constexpr uint32_t kEndOfClusterchain = 0x0FFFFFFFu;

uint32_t NextCluster(const std::vector<uint32_t>& fat, uint32_t cluster,
                     bool mask_upper_4bits) {
  assert(cluster < fat.size());
  uint32_t raw = fat[cluster];
  uint32_t val = mask_upper_4bits ? (raw & kFat32Mask) : raw;
  if (val >= kFat32EocMin) {
    return kEndOfClusterchain;
  }
  return val;
}

std::array<unsigned char, 11> To83Trace(const char* name, int* dot_resets,
                                        bool* overflow_ext) {
  std::array<unsigned char, 11> name83{};
  name83.fill(0x20);
  int i = 0;
  int i83 = 0;
  int dots = 0;
  bool ov = false;
  for (; name[i] != '\0' && i83 < static_cast<int>(name83.size()); ++i, ++i83) {
    if (name[i] == '.') {
      i83 = 7;
      ++dots;
      continue;
    }
    if (i83 >= 8 && dots == 0) {
      ov = true;
    }
    name83[static_cast<size_t>(i83)] =
        static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(name[i])));
  }
  if (dot_resets) *dot_resets = dots;
  if (overflow_ext) *overflow_ext = ov;
  return name83;
}

void VerifySection18_1() {
  std::vector<uint32_t> fat(16, 0);
  fat[2] = 3;
  fat[3] = kEndOfClusterchain;
  fat[5] = 8;
  fat[8] = 6;
  fat[6] = kEndOfClusterchain;
  fat[10] = 0x1000000Bu;  // C1: upper 4 reserved bits set
  fat[11] = 0x2FFFFFFFu;  // EOC with upper 4 bits set

  // C1: false EOC without mask vs cluster 11 with 28-bit mask
  assert(NextCluster(fat, 10, false) == kEndOfClusterchain);
  assert(NextCluster(fat, 10, true) == 11);
  assert(NextCluster(fat, 11, true) == kEndOfClusterchain);

  // Fragmented chain #5 -> #8 -> #6
  std::vector<uint32_t> chain;
  for (uint32_t c = 5; c != kEndOfClusterchain; c = NextCluster(fat, c, true)) {
    chain.push_back(c);
  }
  assert((chain == std::vector<uint32_t>{5, 8, 6}));

  // Cursor batching: 2075 bytes -> unbatched 4150 vs Print(char) batched 2 (2075x reduction)
  constexpr size_t kReadmeBytes = 2075;
  constexpr size_t kUnbatchedCursor = kReadmeBytes * 2;
  constexpr size_t kBatchedCursor = 2;
  assert(kUnbatchedCursor / kBatchedCursor == 2075);

  // C4: NameIsEqual edge cases
  int dots = 0;
  bool ov = false;
  auto multi_dot = To83Trace("A.B.C", &dots, &ov);
  assert(dots == 2);
  assert(std::memcmp(multi_dot.data(), "A       C  ", 11) == 0);

  auto ov10 = To83Trace("1234567890.TXT", &dots, &ov);
  assert(ov);
  assert(std::memcmp(ov10.data(), "12345678TXT", 11) == 0);

  auto ov11 = To83Trace("12345678901.TXT", &dots, &ov);
  assert(ov);
  assert(std::memcmp(ov11.data(), "12345678901", 11) == 0);

  std::cout << "[18.1 OK] FAT32 28-bit mask (C1), fragmented chain 5->8->6, "
               "cursor 4150->2 (2075x), NameIsEqual C4 verified.\n";
}

// =========================================================================
// 18.2: onlyhlt 3 B PIC Raw Binary, sti_after_getmsg & Paging W^X Audit
// =========================================================================
void VerifySection18_2() {
  constexpr std::array<uint8_t, 3> kOnlyHlt{0xF4u, 0xEBu, 0xFDu};
  assert(kOnlyHlt[0] == 0xF4u);  // HLT (1 B)
  assert(kOnlyHlt[1] == 0xEBu);  // JMP rel8 (1 B)
  const int8_t rel8 = static_cast<int8_t>(kOnlyHlt[2]);
  assert(rel8 == -3);
  const int target_offset = 1 + 2 + rel8;  // next RIP (3) + rel8 (-3) = 0
  assert(target_offset == 0);

  // A1: IF=0 deadlock vs IF=1 timer preemption
  auto simulate_hlt = [](bool if_enabled, int ticks) -> int {
    int main_runs = 0;
    for (int t = 0; t < ticks; ++t) {
      if (if_enabled) {
        ++main_runs;
      }
    }
    return main_runs;
  };
  assert(simulate_hlt(false, 5) == 0);
  assert(simulate_hlt(true, 5) == 5);

  // A2: paging.cpp identity-map flags 0x083 (P=1, RW=1, US=0, PS=1, NX=0)
  constexpr uint64_t kPresent = 1ULL << 0;
  constexpr uint64_t kWritable = 1ULL << 1;
  constexpr uint64_t kUser = 1ULL << 2;
  constexpr uint64_t kPageSize2M = 1ULL << 7;
  constexpr uint64_t kNoExecute = 1ULL << 63;

  constexpr uint64_t kDay18bPdFlags = 0x083ULL;
  assert((kDay18bPdFlags & kPresent) != 0);
  assert((kDay18bPdFlags & kWritable) != 0);
  assert((kDay18bPdFlags & kUser) == 0);       // Ring 0 only
  assert((kDay18bPdFlags & kPageSize2M) != 0); // 2 MiB page
  assert((kDay18bPdFlags & kNoExecute) == 0);  // W^X violated!

  constexpr uint64_t kHardenedPdFlags = kNoExecute | 0x087ULL;
  assert((kHardenedPdFlags & kNoExecute) != 0);  // NX enabled
  assert((kHardenedPdFlags & kUser) != 0);       // Ring 3 user

  std::cout << "[18.2 OK] onlyhlt F4 EB FD (rel8=-3 -> 0), IF=0 deadlock vs IF=1 preemption, "
               "paging 0x083 W^X audit verified.\n";
}

// =========================================================================
// 18.3: Elf64_Ehdr Validation, MakeArgVector (R1/R2) & RPN Calculator
// =========================================================================
struct Elf64_Ehdr {
  unsigned char e_ident[16];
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

static_assert(sizeof(Elf64_Ehdr) == 64);
static_assert(offsetof(Elf64_Ehdr, e_machine) == 18);
static_assert(offsetof(Elf64_Ehdr, e_entry) == 24);
static_assert(offsetof(Elf64_Ehdr, e_phoff) == 32);

std::vector<char*> MakeArgVectorSafe(char* command, char* first_arg) {
  std::vector<char*> argv;
  argv.push_back(command);
  if (!first_arg) {
    return argv;  // eeac256 fix for R1
  }
  char* p = first_arg;
  while (true) {
    while (std::isspace(static_cast<unsigned char>(p[0]))) {
      ++p;
    }
    if (p[0] == '\0') break;
    argv.push_back(p);
    while (p[0] != '\0' && !std::isspace(static_cast<unsigned char>(p[0]))) {
      ++p;
    }
    if (p[0] == '\0') break;
    p[0] = '\0';
    ++p;
  }
  return argv;
}

long AtolRawBuggy(const char* s) {
  long v = 0;
  while (*s) {
    v = v * 10 + (*s - '0');
    ++s;
  }
  return v;
}

int EvalRpn(const std::vector<const char*>& argv, bool use_std_atol) {
  std::array<long, 100> stack{};
  int sp = -1;
  for (size_t i = 1; i < argv.size(); ++i) {
    if (std::strcmp(argv[i], "+") == 0) {
      assert(sp >= 1);
      long b = stack[static_cast<size_t>(sp--)];
      long a = stack[static_cast<size_t>(sp--)];
      stack[static_cast<size_t>(++sp)] = a + b;
    } else if (std::strcmp(argv[i], "-") == 0) {
      assert(sp >= 1);
      long b = stack[static_cast<size_t>(sp--)];
      long a = stack[static_cast<size_t>(sp--)];
      stack[static_cast<size_t>(++sp)] = a - b;
    } else {
      assert(sp + 1 < static_cast<int>(stack.size()));
      long v = use_std_atol ? std::atol(argv[i]) : AtolRawBuggy(argv[i]);
      stack[static_cast<size_t>(++sp)] = v;
    }
  }
  if (sp < 0) return 0;
  return static_cast<int>(stack[static_cast<size_t>(sp)]);
}

void VerifySection18_3() {
  // Synthetic ELF64 header check (--image-base 0 -> e_entry = 0x1000 vs 0x201000)
  std::array<uint8_t, 0x2000> buf{};
  Elf64_Ehdr eh{};
  std::memcpy(eh.e_ident, "\x7f" "ELF\x02\x01\x01\x00", 8);
  eh.e_type = 2;      // ET_EXEC
  eh.e_machine = 62;  // EM_X86_64
  eh.e_version = 1;
  eh.e_entry = 0x1000;
  eh.e_ehsize = sizeof(Elf64_Ehdr);
  std::memcpy(buf.data(), &eh, sizeof(eh));

  Elf64_Ehdr parsed{};
  std::memcpy(&parsed, buf.data(), sizeof(parsed));
  assert(std::memcmp(parsed.e_ident, "\x7f" "ELF", 4) == 0);
  assert(parsed.e_machine == 62);
  assert(parsed.e_entry < buf.size());
  constexpr uint64_t kDefaultLldEntry = 0x201000ULL;
  assert(kDefaultLldEntry >= buf.size());  // Rejected without --image-base 0

  // R4 guard: short 3-byte "\x7fEL" must not be fed to memcmp(..., 4)
  constexpr std::array<uint8_t, 3> kShortBad{0x7Fu, 'E', 'L'};
  assert(kShortBad.size() < 4);

  // MakeArgVector & R1 fix
  char cmd[] = "rpn";
  auto no_arg = MakeArgVectorSafe(cmd, nullptr);
  assert(no_arg.size() == 1);
  assert(std::strcmp(no_arg[0], "rpn") == 0);

  char args[] = "  3   4 +  2 - 1 + ";
  auto parsed_argv = MakeArgVectorSafe(cmd, args);
  assert(parsed_argv.size() == 8);
  std::vector<const char*> cargv(parsed_argv.begin(), parsed_argv.end());
  assert(EvalRpn(cargv, true) == 6);
  assert(EvalRpn({"rpn", "10", "3", "-"}, true) == 7);
  assert(EvalRpn({"rpn"}, true) == 0);

  // R6: raw atol("-5") == -25 vs std::atol("-5") == -5
  assert(AtolRawBuggy("-5") == -25);
  assert(EvalRpn({"rpn", "-5", "8", "+"}, true) == 3);

  // 64-bit -> 32-bit return truncation (2147483647 + 1 -> -2147483648)
  long raw_sum = 2147483647L + 1L;
  assert(raw_sum == 2147483648L);
  assert(static_cast<int>(raw_sum) == std::numeric_limits<int>::min());

  std::cout << "[18.3 OK] Elf64_Ehdr 64B, --image-base 0, MakeArgVector (R1/R2), "
               "RPN=6, atol(\"-5\")=-25->3, 64->32bit trunc verified.\n";
}

// =========================================================================
// 18.4: Stdlib Static Archive Resolution, strcmp Sign, & Linker Order
// =========================================================================
int StrcmpSigned(const char* s1, const char* s2) {
  while (*s1 && *s1 == *s2) {
    ++s1;
    ++s2;
  }
  return static_cast<int>(*s1) - static_cast<int>(*s2);
}

int StrcmpUnsigned(const char* s1, const char* s2) {
  while (*s1 && *s1 == *s2) {
    ++s1;
    ++s2;
  }
  return static_cast<int>(static_cast<unsigned char>(*s1)) -
         static_cast<int>(static_cast<unsigned char>(*s2));
}

struct ArchiveObj {
  std::string lib;
  std::string name;
  std::vector<std::string> provides;
  std::vector<std::string> requires_syms;
};

struct LinkResult {
  bool ok = false;
  int passes = 0;
  std::vector<std::string> pulled;
  std::set<std::string> undefined;
};

LinkResult SimulateLink(const std::vector<std::string>& roots,
                        const std::vector<std::string>& lib_order,
                        const std::set<std::string>& stubs,
                        bool single_pass) {
  const std::vector<ArchiveObj> objects = {
      {"-lc", "strcmp.o", {"strcmp"}, {}},
      {"-lc", "atol.o", {"atol"}, {"strtol"}},
      {"-lc", "strtol.o", {"strtol"}, {"_impure_ptr", "__ctype_ptr__"}},
      {"-lc", "impure.o", {"_impure_ptr"}, {}},
      {"-lc", "ctype_.o", {"__ctype_ptr__"}, {}},
      {"-lc", "malloc.o", {"malloc", "free"}, {"sbrk"}},
      {"-lc", "printf.o", {"printf"}, {"write", "fstat", "isatty", "sbrk"}},
      {"-lc++", "new.o", {"_Znwm"}, {"malloc", "free"}},
      {"-lc++abi", "cxa_pure.o", {"__cxa_pure_virtual"}, {"_exit", "getpid", "kill"}},
  };

  std::set<std::string> defined = stubs;
  std::set<std::string> undef(roots.begin(), roots.end());
  std::set<std::string> used;
  LinkResult res;

  auto scan_lib = [&](const std::string& lib) -> bool {
    bool changed = false;
    for (const auto& obj : objects) {
      if (obj.lib != lib) continue;
      std::string key = obj.lib + ":" + obj.name;
      if (used.contains(key)) continue;
      bool needed = false;
      for (const auto& sym : obj.provides) {
        if (undef.contains(sym)) {
          needed = true;
          break;
        }
      }
      if (!needed) continue;
      used.insert(key);
      res.pulled.push_back(key);
      changed = true;
      for (const auto& sym : obj.provides) {
        defined.insert(sym);
        undef.erase(sym);
      }
      for (const auto& req : obj.requires_syms) {
        if (!defined.contains(req)) {
          undef.insert(req);
        }
      }
    }
    return changed;
  };

  if (single_pass) {
    res.passes = 1;
    for (const auto& lib : lib_order) {
      while (scan_lib(lib)) {
      }
    }
  } else {
    while (true) {
      ++res.passes;
      bool progress = false;
      for (const auto& lib : lib_order) {
        if (scan_lib(lib)) progress = true;
      }
      if (!progress) break;
    }
  }
  for (const auto& s : stubs) undef.erase(s);
  res.undefined = undef;
  res.ok = undef.empty();
  return res;
}

void VerifySection18_4() {
  // strcmp signed vs unsigned ISO C behavior
  const char a[2] = {static_cast<char>(0x80), '\0'};
  const char b[2] = {static_cast<char>(0x7F), '\0'};
  assert(StrcmpSigned(a, b) == -255);
  assert(StrcmpUnsigned(a, b) == 1);
  assert(std::strcmp(a, b) > 0);

  // std::atol("-5") == -5
  assert(std::atol("-5") == -5);
  assert(std::atol("  42") == 42);
  assert(std::atol("12abc") == 12);

  // rpn links 5 objects without OS stubs
  auto rpn_res = SimulateLink({"strcmp", "atol"}, {"-lc", "-lc++", "-lc++abi"}, {}, false);
  assert(rpn_res.ok);
  assert(rpn_res.pulled.size() == 5);
  assert(rpn_res.undefined.empty());

  // malloc / printf / __cxa_pure_virtual pull OS stub dependencies
  auto malloc_res = SimulateLink({"malloc"}, {"-lc", "-lc++", "-lc++abi"}, {}, false);
  assert(!malloc_res.ok);
  assert(malloc_res.undefined == std::set<std::string>{"sbrk"});

  auto printf_res = SimulateLink({"printf"}, {"-lc", "-lc++", "-lc++abi"}, {}, false);
  assert(!printf_res.ok);
  assert((printf_res.undefined == std::set<std::string>{"fstat", "isatty", "sbrk", "write"}));

  auto cxa_res = SimulateLink({"__cxa_pure_virtual"}, {"-lc", "-lc++", "-lc++abi"}, {}, false);
  assert(!cxa_res.ok);
  assert((cxa_res.undefined == std::set<std::string>{"_exit", "getpid", "kill"}));

  // GNU ld single-pass order sensitivity vs ld.lld rescan
  const std::set<std::string> stubs = {"sbrk", "write", "fstat", "isatty", "_exit", "getpid", "kill"};
  auto gnu_bad = SimulateLink({"_Znwm"}, {"-lc", "-lc++", "-lc++abi"}, stubs, true);
  assert(!gnu_bad.ok);
  assert((gnu_bad.undefined == std::set<std::string>{"free", "malloc"}));

  auto gnu_good = SimulateLink({"_Znwm"}, {"-lc++abi", "-lc++", "-lc"}, stubs, true);
  assert(gnu_good.ok);
  assert(gnu_good.passes == 1);

  auto lld_res = SimulateLink({"_Znwm"}, {"-lc", "-lc++", "-lc++abi"}, stubs, false);
  assert(lld_res.ok);
  assert(lld_res.passes >= 2);

  std::cout << "[18.4 OK] strcmp(-255->+1), atol(\"-5\")=-5, rpn 5 objs/0 stubs, "
               "GNU ld vs ld.lld rescan verified.\n";
}

}  // namespace mikan_ch18_ex

int main() {
  mikan_ch18_ex::VerifySection18_1();
  mikan_ch18_ex::VerifySection18_2();
  mikan_ch18_ex::VerifySection18_3();
  mikan_ch18_ex::VerifySection18_4();
  std::cout << "All Chapter 18 exercises verified successfully!\n";
  return 0;
}
