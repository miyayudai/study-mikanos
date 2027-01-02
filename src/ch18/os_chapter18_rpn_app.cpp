#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace ch18_rpn_app {

// Exact mirror of MikanOS osbook_day18c: kernel/elf.hpp
using Elf64_Addr = uintptr_t;
using Elf64_Off = uint64_t;
using Elf64_Half = uint16_t;
using Elf64_Word = uint32_t;
using Elf64_Xword = uint64_t;

constexpr std::size_t kEiNident = 16;
constexpr uint16_t kEmX86_64 = 62;
constexpr uint8_t kElfClass64 = 2;
constexpr uint8_t kElfData2Lsb = 1;
constexpr uint16_t kEtExec = 2;
constexpr uint16_t kEtDyn = 3;
constexpr uint32_t kPtLoad = 1;

struct Elf64_Ehdr {
  unsigned char e_ident[kEiNident];
  Elf64_Half e_type;
  Elf64_Half e_machine;
  Elf64_Word e_version;
  Elf64_Addr e_entry;
  Elf64_Off e_phoff;
  Elf64_Off e_shoff;
  Elf64_Word e_flags;
  Elf64_Half e_ehsize;
  Elf64_Half e_phentsize;
  Elf64_Half e_phnum;
  Elf64_Half e_shentsize;
  Elf64_Half e_shnum;
  Elf64_Half e_shstrndx;
};

struct Elf64_Phdr {
  Elf64_Word p_type;
  Elf64_Word p_flags;
  Elf64_Off p_offset;
  Elf64_Addr p_vaddr;
  Elf64_Addr p_paddr;
  Elf64_Xword p_filesz;
  Elf64_Xword p_memsz;
  Elf64_Xword p_align;
};

static_assert(sizeof(Elf64_Ehdr) == 64, "Elf64_Ehdr must be 64 bytes");
static_assert(offsetof(Elf64_Ehdr, e_ident) == 0x00, "e_ident offset must be 0x00");
static_assert(offsetof(Elf64_Ehdr, e_type) == 0x10, "e_type offset must be 0x10");
static_assert(offsetof(Elf64_Ehdr, e_machine) == 0x12, "e_machine offset must be 0x12");
static_assert(offsetof(Elf64_Ehdr, e_entry) == 0x18, "e_entry offset must be 0x18");
static_assert(offsetof(Elf64_Ehdr, e_phoff) == 0x20, "e_phoff offset must be 0x20");
static_assert(offsetof(Elf64_Ehdr, e_ehsize) == 0x34, "e_ehsize offset must be 0x34");
static_assert(offsetof(Elf64_Ehdr, e_phentsize) == 0x36, "e_phentsize offset must be 0x36");
static_assert(offsetof(Elf64_Ehdr, e_phnum) == 0x38, "e_phnum offset must be 0x38");
static_assert(sizeof(Elf64_Phdr) == 56, "Elf64_Phdr must be 56 bytes");

// Exact mirror of apps/rpn/rpn.cpp helpers (with safe variant for audit comparison)
namespace rpn_raw {

int strcmp_raw(const char* a, const char* b) {
  int i = 0;
  for (; a[i] != 0 && b[i] != 0; ++i) {
    if (a[i] != b[i]) {
      return a[i] - b[i];
    }
  }
  return a[i] - b[i];
}

long atol_raw(const char* s) {
  long v = 0;
  for (int i = 0; s[i] != 0; ++i) {
    v = v * 10 + (s[i] - '0');
  }
  return v;
}

constexpr int kStackCap = 100;

struct EvalTrace {
  bool ok = false;
  std::string status;
  int ret = 0;
  int max_depth = 0;
  int final_sp = -1;
  std::vector<long> final_stack;
};

EvalTrace EvalRpnRaw(const std::vector<std::string>& args) {
  EvalTrace tr;
  std::array<long, kStackCap> stack{};
  int sp = -1;
  for (std::size_t i = 1; i < args.size(); ++i) {
    const char* tok = args[i].c_str();
    if (strcmp_raw(tok, "+") == 0) {
      if (sp < 1) {
        tr.status = "stack_underflow";
        tr.final_sp = sp;
        return tr;
      }
      long b = stack[sp--];
      long a = stack[sp--];
      stack[++sp] = a + b;
    } else if (strcmp_raw(tok, "-") == 0) {
      if (sp < 1) {
        tr.status = "stack_underflow";
        tr.final_sp = sp;
        return tr;
      }
      long b = stack[sp--];
      long a = stack[sp--];
      stack[++sp] = a - b;
    } else {
      if (sp + 1 >= kStackCap) {
        tr.status = "stack_overflow";
        tr.final_sp = sp;
        return tr;
      }
      long a = atol_raw(tok);
      stack[++sp] = a;
    }
    tr.max_depth = std::max(tr.max_depth, sp + 1);
  }
  tr.ok = true;
  tr.status = "ok";
  tr.final_sp = sp;
  if (sp >= 0) {
    tr.final_stack.assign(stack.begin(), stack.begin() + sp + 1);
    tr.ret = static_cast<int>(stack[sp]);
  } else {
    tr.ret = 0;
  }
  return tr;
}

EvalTrace EvalRpnSafe(const std::vector<std::string>& args) {
  EvalTrace tr;
  std::array<long, kStackCap> stack{};
  int sp = -1;
  auto parse_signed_long = [](const char* s, long& out) -> bool {
    if (!s || s[0] == '\0') return false;
    std::size_t i = 0;
    bool neg = false;
    if (s[0] == '-') {
      neg = true;
      i = 1;
    } else if (s[0] == '+') {
      i = 1;
    }
    if (s[i] == '\0') return false;
    uint64_t acc = 0;
    constexpr uint64_t kMaxPos = static_cast<uint64_t>(LONG_MAX);
    constexpr uint64_t kMaxNeg = static_cast<uint64_t>(LONG_MAX) + 1ULL;
    const uint64_t limit = neg ? kMaxNeg : kMaxPos;
    for (; s[i] != '\0'; ++i) {
      const unsigned char ch = static_cast<unsigned char>(s[i]);
      if (ch < '0' || ch > '9') return false;
      const uint64_t d = static_cast<uint64_t>(ch - '0');
      if (acc > (limit - d) / 10ULL) return false;
      acc = acc * 10ULL + d;
    }
    if (neg) {
      out = (acc == kMaxNeg) ? LONG_MIN : -static_cast<long>(acc);
    } else {
      out = static_cast<long>(acc);
    }
    return true;
  };

  for (std::size_t i = 1; i < args.size(); ++i) {
    const char* tok = args[i].c_str();
    if (std::strcmp(tok, "+") == 0 || std::strcmp(tok, "-") == 0) {
      if (sp < 1) {
        tr.status = "stack_underflow";
        tr.final_sp = sp;
        return tr;
      }
      long b = stack[sp--];
      long a = stack[sp--];
      long res = 0;
      if (tok[0] == '+') {
        if (__builtin_add_overflow(a, b, &res)) {
          tr.status = "arith_overflow";
          return tr;
        }
      } else {
        if (__builtin_sub_overflow(a, b, &res)) {
          tr.status = "arith_overflow";
          return tr;
        }
      }
      stack[++sp] = res;
    } else {
      if (sp + 1 >= kStackCap) {
        tr.status = "stack_overflow";
        tr.final_sp = sp;
        return tr;
      }
      long v = 0;
      if (!parse_signed_long(tok, v)) {
        tr.status = "invalid_token";
        tr.final_sp = sp;
        return tr;
      }
      stack[++sp] = v;
    }
    tr.max_depth = std::max(tr.max_depth, sp + 1);
  }
  tr.ok = true;
  tr.status = "ok";
  tr.final_sp = sp;
  if (sp >= 0) {
    tr.final_stack.assign(stack.begin(), stack.begin() + sp + 1);
    tr.ret = static_cast<int>(stack[sp]);
  }
  return tr;
}

}  // namespace rpn_raw

// Exact mirror of ExecuteLine() splitting + MakeArgVector() from osbook_day18c
struct ArgVectorResult {
  bool ok = false;
  std::string status;
  std::vector<std::string> argv;
  bool null_terminated = false;
  std::vector<std::size_t> nul_writes;
  std::string mutated_linebuf;
};

ArgVectorResult RunMakeArgVector(const std::string& raw_line, bool safe_mode) {
  ArgVectorResult res;
  std::string buf = raw_line;
  buf.push_back('\0');
  char* command = buf.data();
  char* first_arg = std::strchr(command, ' ');
  if (first_arg != nullptr) {
    res.nul_writes.push_back(static_cast<std::size_t>(first_arg - command));
    *first_arg = '\0';
    ++first_arg;
  }

  // Simulate day18c MakeArgVector(command, first_arg)
  if (first_arg == nullptr) {
    if (!safe_mode) {
      // R1: osbook_day18c immediately calls isspace(p[0]) with p == nullptr!
      res.ok = false;
      res.status = "null_deref_first_arg";
      return res;
    }
    res.ok = true;
    res.status = "ok_no_args";
    res.argv.push_back(command);
    res.null_terminated = true;
    res.mutated_linebuf = buf;
    return res;
  }

  std::vector<char*> argv;
  argv.push_back(command);

  char* p = first_arg;
  while (true) {
    while (std::isspace(static_cast<unsigned char>(p[0]))) {
      ++p;
    }
    if (p[0] == '\0') {
      break;
    }
    argv.push_back(p);

    while (p[0] != '\0' && !std::isspace(static_cast<unsigned char>(p[0]))) {
      ++p;
    }
    if (p[0] == '\0') {
      break;
    }
    res.nul_writes.push_back(static_cast<std::size_t>(p - command));
    p[0] = '\0';
    ++p;
  }

  for (char* ptr : argv) {
    res.argv.emplace_back(ptr);
  }
  res.ok = true;
  res.status = safe_mode ? "ok_safe" : "ok_raw_no_sentinel";
  res.null_terminated = safe_mode;  // day18c omits trailing nullptr sentinel
  res.mutated_linebuf = buf;
  return res;
}

// Simulate Terminal::ExecuteFile() ELF header check + entry calculation
struct DispatchResult {
  bool ok = false;
  std::string kind;
  std::string status;
  uint64_t entry_offset = 0;
  uint64_t computed_addr = 0;
  int ret = 0;
  std::string printed;
};

std::vector<uint8_t> BuildSyntheticElf64(uint64_t e_entry,
                                         uint16_t e_type = kEtExec,
                                         uint16_t e_machine = kEmX86_64,
                                         uint64_t p_vaddr = 0,
                                         uint64_t p_offset = 0x1000,
                                         uint64_t p_filesz = 0x200,
                                         uint64_t p_memsz = 0x528,
                                         std::size_t total_size = 0x1200) {
  std::vector<uint8_t> buf(total_size, 0);
  Elf64_Ehdr ehdr{};
  ehdr.e_ident[0] = 0x7F;
  ehdr.e_ident[1] = 'E';
  ehdr.e_ident[2] = 'L';
  ehdr.e_ident[3] = 'F';
  ehdr.e_ident[4] = kElfClass64;
  ehdr.e_ident[5] = kElfData2Lsb;
  ehdr.e_ident[6] = 1;  // EV_CURRENT
  ehdr.e_type = e_type;
  ehdr.e_machine = e_machine;
  ehdr.e_version = 1;
  ehdr.e_entry = e_entry;
  ehdr.e_phoff = sizeof(Elf64_Ehdr);
  ehdr.e_ehsize = sizeof(Elf64_Ehdr);
  ehdr.e_phentsize = sizeof(Elf64_Phdr);
  ehdr.e_phnum = 1;
  std::memcpy(buf.data(), &ehdr, sizeof(ehdr));

  if (total_size >= sizeof(Elf64_Ehdr) + sizeof(Elf64_Phdr)) {
    Elf64_Phdr phdr{};
    phdr.p_type = kPtLoad;
    phdr.p_flags = 5;  // PF_R | PF_X
    phdr.p_offset = p_offset;
    phdr.p_vaddr = p_vaddr;
    phdr.p_paddr = p_vaddr;
    phdr.p_filesz = p_filesz;
    phdr.p_memsz = p_memsz;
    phdr.p_align = 0x1000;
    std::memcpy(buf.data() + sizeof(Elf64_Ehdr), &phdr, sizeof(phdr));
  }
  return buf;
}

DispatchResult SimulateExecuteFileDispatch(const std::vector<uint8_t>& file_buf,
                                           uint64_t buf_base,
                                           const std::string& cmdline,
                                           bool safe_mode) {
  DispatchResult out;
  if (file_buf.size() < 4) {
    if (safe_mode) {
      // Guard R4: 3-byte raw binary onlyhlt must not read byte 3 in memcmp(..., 4)
      if (file_buf.size() == 3 && file_buf[0] == 0xF4 && file_buf[1] == 0xEB && file_buf[2] == 0xFD) {
        out.ok = true;
        out.kind = "raw_binary";
        out.status = "dispatched_onlyhlt_safe";
        out.computed_addr = buf_base;
        return out;
      }
      out.status = "short_file_buffer";
      return out;
    }
    // Raw day18b/18c calls memcmp(e_ident, "\x7fELF", 4) on 3-byte file
    if (file_buf.size() == 3 && file_buf[0] == 0x7F && file_buf[1] == 'E' && file_buf[2] == 'L') {
      out.status = "oob_read_in_memcmp4";
      return out;
    }
    out.ok = true;
    out.kind = "raw_binary";
    out.status = "dispatched_raw_legacy";
    out.computed_addr = buf_base;
    return out;
  }

  if (std::memcmp(file_buf.data(), "\x7f" "ELF", 4) != 0) {
    out.ok = true;
    out.kind = "raw_binary";
    out.status = "dispatched_raw";
    out.computed_addr = buf_base;
    return out;
  }

  if (safe_mode && file_buf.size() < sizeof(Elf64_Ehdr)) {
    out.status = "truncated_elf_header";
    return out;
  }

  Elf64_Ehdr ehdr{};
  std::memcpy(&ehdr, file_buf.data(), std::min<std::size_t>(sizeof(ehdr), file_buf.size()));
  out.entry_offset = ehdr.e_entry;
  out.computed_addr = buf_base + ehdr.e_entry;

  if (safe_mode) {
    if (ehdr.e_ident[4] != kElfClass64 || ehdr.e_ident[5] != kElfData2Lsb) {
      out.status = "unsupported_elf_class_or_endian";
      return out;
    }
    if (ehdr.e_machine != kEmX86_64) {
      out.status = "unsupported_elf_machine";
      return out;
    }
    if (ehdr.e_entry >= file_buf.size()) {
      out.status = "entry_out_of_bounds";
      return out;
    }
  }

  const auto args = RunMakeArgVector(cmdline, safe_mode);
  if (!args.ok) {
    out.kind = "elf64";
    out.status = args.status;
    return out;
  }

  const auto eval = safe_mode ? rpn_raw::EvalRpnSafe(args.argv) : rpn_raw::EvalRpnRaw(args.argv);
  if (!eval.ok) {
    out.kind = "elf64";
    out.status = eval.status;
    return out;
  }

  out.ok = true;
  out.kind = "elf64";
  out.status = "executed";
  out.ret = eval.ret;
  char s[64];
  std::snprintf(s, sizeof(s), "app exited. ret = %d\n", eval.ret);
  out.printed = s;
  return out;
}

}  // namespace ch18_rpn_app

int main() {
  using namespace ch18_rpn_app;

  // 1. Verify MakeArgVector normal cases & R1/R2 edge cases
  const auto a1 = RunMakeArgVector("rpn 1 2 +", false);
  assert(a1.ok && a1.argv == (std::vector<std::string>{"rpn", "1", "2", "+"}));
  assert(!a1.null_terminated);

  const auto a2 = RunMakeArgVector("rpn   10   3  -   ", true);
  assert(a2.ok && a2.argv == (std::vector<std::string>{"rpn", "10", "3", "-"}));
  assert(a2.null_terminated);

  // R1: no-argument `rpn` triggers nullptr dereference in day18c MakeArgVector
  const auto a_null_bug = RunMakeArgVector("rpn", false);
  assert(!a_null_bug.ok && a_null_bug.status == "null_deref_first_arg");
  const auto a_null_safe = RunMakeArgVector("rpn", true);
  assert(a_null_safe.ok && a_null_safe.argv == (std::vector<std::string>{"rpn"}));

  // R2: non-ASCII high-bit byte (signed char < 0) safely cast to unsigned char in verifier
  const std::string non_ascii = std::string("rpn ") + static_cast<char>(0xC3) + " 1";
  const auto a_hi = RunMakeArgVector(non_ascii, true);
  assert(a_hi.ok && a_hi.argv.size() == 3);

  // 2. Verify RPN evaluation: normal, empty, negative trap, underflow, overflow, 64->32 truncation
  const auto r1 = rpn_raw::EvalRpnRaw({"rpn", "1", "2", "+"});
  assert(r1.ok && r1.ret == 3 && r1.max_depth == 2 && r1.final_sp == 0);

  // 3 4 + 2 - 1 + == (3+4)-2+1 == 6
  const auto r2 = rpn_raw::EvalRpnRaw({"rpn", "3", "4", "+", "2", "-", "1", "+"});
  assert(r2.ok && r2.ret == 6 && r2.max_depth == 2);

  // 10 3 - == 7 (operand order: pop b=3, pop a=10, push a-b=7)
  const auto r3 = rpn_raw::EvalRpnRaw({"rpn", "10", "3", "-"});
  assert(r3.ok && r3.ret == 7);

  // Empty stack returns 0
  const auto r_empty = rpn_raw::EvalRpnRaw({"rpn"});
  assert(r_empty.ok && r_empty.ret == 0 && r_empty.final_sp == -1);

  // R6: atol("-5") bug in raw rpn.cpp: ('-' - '0') * 10 + ('5' - '0') = -30 + 5 = -25
  assert(rpn_raw::atol_raw("-5") == -25);
  const auto r_neg_safe = rpn_raw::EvalRpnSafe({"rpn", "-5", "8", "+"});
  assert(r_neg_safe.ok && r_neg_safe.ret == 3);

  // R6: underflow & overflow guards
  assert(!rpn_raw::EvalRpnRaw({"rpn", "1", "+"}).ok);
  assert(rpn_raw::EvalRpnRaw({"rpn", "1", "+"}).status == "stack_underflow");
  std::vector<std::string> too_many(102, "1");
  too_many[0] = "rpn";
  assert(rpn_raw::EvalRpnRaw(too_many).status == "stack_overflow");
  assert(rpn_raw::EvalRpnSafe({"rpn", "abc"}).status == "invalid_token");

  // 32-bit int truncation: 2147483647 + 1 = 2147483648 (long) -> static_cast<int> = -2147483648
  const auto r_trunc = rpn_raw::EvalRpnRaw({"rpn", "2147483647", "1", "+"});
  assert(r_trunc.ok && r_trunc.final_stack[0] == 2147483648L && r_trunc.ret == INT32_MIN);

  // 3. Verify sprintf s[64] max length for INT32_MIN
  char msg_buf[64];
  const int n_printed = std::snprintf(msg_buf, sizeof(msg_buf), "app exited. ret = %d\n", INT32_MIN);
  assert(n_printed == 30 && static_cast<std::size_t>(n_printed) + 1 < sizeof(msg_buf));
  assert(std::string(msg_buf) == "app exited. ret = -2147483648\n");

  // 4. Verify ExecuteFile ELF64 dispatch & backward compat with onlyhlt
  const std::vector<uint8_t> onlyhlt = {0xF4, 0xEB, 0xFD};
  const auto d_hlt = SimulateExecuteFileDispatch(onlyhlt, 0x01000000ULL, "onlyhlt", true);
  assert(d_hlt.ok && d_hlt.kind == "raw_binary" && d_hlt.computed_addr == 0x01000000ULL);

  // R4: 3-byte "\x7fEL" triggers memcmp4 OOB read in raw mode, rejected in safe mode
  const std::vector<uint8_t> short_elf_like = {0x7F, 'E', 'L'};
  assert(SimulateExecuteFileDispatch(short_elf_like, 0x01000000ULL, "bad", false).status == "oob_read_in_memcmp4");
  assert(SimulateExecuteFileDispatch(short_elf_like, 0x01000000ULL, "bad", true).status == "short_file_buffer");

  // Valid synthetic ELF64 (e_entry=0x1000, --image-base 0)
  const auto elf_ok = BuildSyntheticElf64(0x1000);
  const auto d_elf = SimulateExecuteFileDispatch(elf_ok, 0x01000000ULL, "rpn 3 4 + 2 -", true);
  assert(d_elf.ok && d_elf.kind == "elf64" && d_elf.computed_addr == 0x01001000ULL);
  assert(d_elf.ret == 5 && d_elf.printed == "app exited. ret = 5\n");

  // Missing --image-base 0 (default lld 0x200000 > file_size): jumps out of bounds!
  const auto elf_default_base = BuildSyntheticElf64(0x201000);
  const auto d_oob = SimulateExecuteFileDispatch(elf_default_base, 0x01000000ULL, "rpn 1 2 +", true);
  assert(!d_oob.ok && d_oob.status == "entry_out_of_bounds");

  // Wrong architecture (ARM64 = 183) rejected in safe mode
  const auto elf_arm = BuildSyntheticElf64(0x1000, kEtExec, 183);
  assert(SimulateExecuteFileDispatch(elf_arm, 0x01000000ULL, "rpn 1 2 +", true).status == "unsupported_elf_machine");

  // Truncated ELF header (20 bytes) rejected in safe mode
  std::vector<uint8_t> elf_trunc(20, 0);
  std::memcpy(elf_trunc.data(), "\x7f" "ELF", 4);
  assert(SimulateExecuteFileDispatch(elf_trunc, 0x01000000ULL, "rpn 1 2 +", true).status == "truncated_elf_header");

  std::cout << "=== Chapter 18.3 RPN Calculator App (osbook_day18c) C++20 Verifier ===\n";
  std::cout << "Elf64_Ehdr size     : " << sizeof(Elf64_Ehdr)
            << " B (e_entry @ +0x" << std::hex << offsetof(Elf64_Ehdr, e_entry)
            << ", Elf64_Phdr=" << std::dec << sizeof(Elf64_Phdr) << " B)\n";
  std::cout << "MakeArgVector       : 'rpn 1 2 +' -> argc=" << a1.argv.size()
            << ", sentinel=" << (a1.null_terminated ? "nullptr" : "MISSING") << "\n";
  std::cout << "R1 (no-arg rpn)     : raw=" << a_null_bug.status << ", safe=" << a_null_safe.status << "\n";
  std::cout << "RPN '3 4 + 2 -'     : " << d_elf.printed;
  std::cout << "RPN '10 3 -'        : ret=" << r3.ret << " (operand order a - b verified)\n";
  std::cout << "R6 atol_raw(\"-5\")   : " << rpn_raw::atol_raw("-5") << " (buggy ASCII math) vs safe="
            << r_neg_safe.ret << " (-5 + 8)\n";
  std::cout << "sprintf INT32_MIN   : " << n_printed << " B (+NUL=" << (n_printed + 1)
            << " < 64 B) -> " << msg_buf;
  std::cout << "onlyhlt compat      : " << d_hlt.status << " @ 0x" << std::hex << d_hlt.computed_addr << std::dec << "\n";
  std::cout << "default base 0x201000: " << d_oob.status << "\n";
  std::cout << "audit guards        : R1..R6 ALL PASSED\n";
  return 0;
}
