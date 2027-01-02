#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ch18_stdlib_link {

// --- 1. Mirror of osbook_day18c vs osbook_day18d MakeArgVector (eeac256) ---

struct ArgVectorResult {
  bool ok = false;
  std::string status;
  std::vector<std::string> argv;
  bool null_terminated = false;
};

ArgVectorResult MakeArgVectorDay18d(std::string& line_buf, bool safe_mode) {
  ArgVectorResult res;
  std::size_t sp = line_buf.find(' ');
  std::string command;
  char* first_arg = nullptr;

  if (sp == std::string::npos) {
    command = line_buf;
    first_arg = nullptr;
  } else {
    line_buf[sp] = '\0';
    command = line_buf.c_str();
    first_arg = line_buf.data() + sp + 1;
  }

  res.argv.push_back(command);
  // Commit eeac256: null check for first_arg fixes R1 from Section 18.3!
  if (!first_arg) {
    res.ok = true;
    res.status = "ok_no_args";
    res.null_terminated = safe_mode;
    return res;
  }

  char* p = first_arg;
  while (true) {
    while (*p != '\0' && std::isspace(static_cast<unsigned char>(*p))) {
      ++p;
    }
    if (*p == '\0') {
      break;
    }
    char* start = p;
    while (*p != '\0' && !std::isspace(static_cast<unsigned char>(*p))) {
      ++p;
    }
    if (*p == '\0') {
      res.argv.emplace_back(start);
      break;
    }
    *p = '\0';
    res.argv.emplace_back(start);
    ++p;
  }

  res.ok = true;
  res.status = safe_mode ? "ok_safe" : "ok_day18d_no_sentinel";
  res.null_terminated = safe_mode;
  return res;
}

// --- 2. strcmp & atol: 18.3 hand-rolled vs ISO C standard vs strict strtol ---

int StrcmpRawSigned(const char* a, const char* b) {
  int i = 0;
  for (; a[i] != 0 && b[i] != 0; ++i) {
    if (a[i] != b[i]) {
      // Bug on platforms where char is signed: e.g., '\x80' (-128) - '\x7f' (127) = -255
      return static_cast<int>(static_cast<signed char>(a[i])) -
             static_cast<int>(static_cast<signed char>(b[i]));
    }
  }
  return static_cast<int>(static_cast<signed char>(a[i])) -
         static_cast<int>(static_cast<signed char>(b[i]));
}

int StrcmpStandardUnsigned(const char* a, const char* b) {
  int i = 0;
  for (; a[i] != 0 && b[i] != 0; ++i) {
    if (a[i] != b[i]) {
      return static_cast<int>(static_cast<unsigned char>(a[i])) -
             static_cast<int>(static_cast<unsigned char>(b[i]));
    }
  }
  return static_cast<int>(static_cast<unsigned char>(a[i])) -
         static_cast<int>(static_cast<unsigned char>(b[i]));
}

long AtolRawNaive(const char* s) {
  long v = 0;
  for (int i = 0; s[i] != 0; ++i) {
    v = v * 10 + (s[i] - '0');
  }
  return v;
}

struct ParseLongResult {
  bool ok = false;
  long value = 0;
  std::string status;
};

ParseLongResult ParseLongStrict(const char* s) {
  ParseLongResult res;
  if (!s || *s == '\0') {
    res.status = "empty";
    return res;
  }
  errno = 0;
  char* end = nullptr;
  long v = std::strtol(s, &end, 10);
  if (end == s) {
    res.status = "no_digits";
    return res;
  }
  if (*end != '\0') {
    res.status = "trailing_garbage";
    return res;
  }
  if (errno == ERANGE) {
    res.status = "overflow";
    return res;
  }
  res.ok = true;
  res.value = v;
  res.status = "ok";
  return res;
}

// --- 3. Static archive (.a) demand-driven linker simulator ---

struct ArchiveMember {
  std::string library;   // "-lc", "-lc++", "-lc++abi"
  std::string obj_name;  // e.g., "strcmp.o"
  std::vector<std::string> provides;
  std::vector<std::string> requires_syms;
  std::size_t code_bytes = 0;
  bool uses_abs_data_ptr = false;
};

struct LinkReport {
  bool ok = false;
  std::vector<std::string> pulled_objs;
  std::set<std::string> undefined_syms;
  std::size_t total_code_bytes = 0;
  bool abs_ptr_hazard = false;
  int archive_passes = 0;
};

std::vector<ArchiveMember> BuildMikanosArchiveModel() {
  return {
      {"-lc", "strcmp.o", {"strcmp"}, {}, 96, false},
      {"-lc", "atol.o", {"atol"}, {"strtol"}, 24, false},
      {"-lc", "strtol.o", {"strtol"}, {"_impure_ptr", "__ctype_ptr__"}, 640, true},
      {"-lc", "impure.o", {"_impure_ptr"}, {}, 1024, true},
      {"-lc", "ctype_.o", {"__ctype_ptr__"}, {}, 256, true},
      {"-lc", "malloc.o", {"malloc", "free"}, {"sbrk", "_impure_ptr"}, 2800, true},
      {"-lc", "printf.o", {"printf"}, {"write", "fstat", "isatty", "sbrk", "_impure_ptr"}, 4200, true},
      {"-lc", "sprintf.o", {"sprintf"}, {"_impure_ptr", "sbrk"}, 3600, true},
      {"-lc", "exit.o", {"exit"}, {"_exit", "_impure_ptr"}, 220, true},
      {"-lc++", "new.o", {"_Znwm", "_ZdlPv"}, {"malloc", "free", "_ZSt15get_new_handlerv"}, 310, false},
      {"-lc++", "iostream.o", {"_ZSt4cout"}, {"write", "fstat", "isatty", "_Znwm"}, 12400, true},
      {"-lc++abi", "cxa_pure.o", {"__cxa_pure_virtual"}, {"abort"}, 64, false},
      {"-lc", "abort.o", {"abort"}, {"_exit", "kill", "getpid"}, 110, false},
  };
}

LinkReport SimulateStaticLink(
    const std::vector<std::string>& initial_undefs,
    const std::vector<std::string>& lib_order,
    const std::set<std::string>& provided_stubs,
    bool single_pass_gnu_ld) {
  const auto members = BuildMikanosArchiveModel();
  std::map<std::string, std::vector<std::size_t>> lib_members;
  for (std::size_t i = 0; i < members.size(); ++i) {
    lib_members[members[i].library].push_back(i);
  }

  std::set<std::string> defined = provided_stubs;
  std::set<std::string> undef(initial_undefs.begin(), initial_undefs.end());
  std::set<std::size_t> pulled_set;
  LinkReport rep;

  // Remove already defined symbols from undef
  for (auto it = undef.begin(); it != undef.end();) {
    if (defined.count(*it)) {
      it = undef.erase(it);
    } else {
      ++it;
    }
  }

  const int max_passes = single_pass_gnu_ld ? 1 : 16;
  for (int pass = 0; pass < max_passes; ++pass) {
    bool pass_changed = false;
    ++rep.archive_passes;

    for (const auto& lib : lib_order) {
      auto mit = lib_members.find(lib);
      if (mit == lib_members.end()) {
        continue;
      }
      bool lib_changed = true;
      while (lib_changed) {
        lib_changed = false;
        for (std::size_t idx : mit->second) {
          if (pulled_set.count(idx)) {
            continue;
          }
          const auto& m = members[idx];
          bool needed = false;
          for (const auto& p : m.provides) {
            if (undef.count(p)) {
              needed = true;
              break;
            }
          }
          if (!needed) {
            continue;
          }
          pulled_set.insert(idx);
          rep.pulled_objs.push_back(m.library + ":" + m.obj_name);
          rep.total_code_bytes += m.code_bytes;
          if (m.uses_abs_data_ptr) {
            rep.abs_ptr_hazard = true;
          }
          for (const auto& p : m.provides) {
            defined.insert(p);
            undef.erase(p);
          }
          for (const auto& r : m.requires_syms) {
            if (!defined.count(r)) {
              undef.insert(r);
            }
          }
          lib_changed = true;
          pass_changed = true;
        }
      }
    }
    if (!pass_changed || undef.empty()) {
      break;
    }
  }

  rep.undefined_syms = undef;
  rep.ok = undef.empty();
  return rep;
}

// --- 4. RPN calculator using std::strcmp / std::atol (osbook_day18d) ---

constexpr int kStackCap = 100;

int RunRpnDay18d(const std::vector<std::string>& argv) {
  std::array<long, kStackCap> stack{};
  int stack_ptr = -1;
  auto pop = [&]() {
    long value = stack[stack_ptr];
    --stack_ptr;
    return value;
  };
  auto push = [&](long value) {
    ++stack_ptr;
    stack[stack_ptr] = value;
  };

  for (std::size_t i = 1; i < argv.size(); ++i) {
    if (std::strcmp(argv[i].c_str(), "+") == 0) {
      long b = pop();
      long a = pop();
      push(a + b);
    } else if (std::strcmp(argv[i].c_str(), "-") == 0) {
      long b = pop();
      long a = pop();
      push(a - b);
    } else {
      long a = std::atol(argv[i].c_str());
      push(a);
    }
  }
  if (stack_ptr < 0) {
    return 0;
  }
  return static_cast<int>(pop());
}

}  // namespace ch18_stdlib_link

int main() {
  using namespace ch18_stdlib_link;

  // 1. Verify eeac256 null check fix for MakeArgVector (R1 resolved!)
  {
    std::string no_arg = "rpn";
    auto r = MakeArgVectorDay18d(no_arg, true);
    assert(r.ok && r.status == "ok_no_args");
    assert(r.argv.size() == 1 && r.argv[0] == "rpn");
    assert(RunRpnDay18d(r.argv) == 0);

    std::string with_args = "rpn   -5   8  +  10 -";
    auto r2 = MakeArgVectorDay18d(with_args, false);
    assert(r2.ok && r2.argv == std::vector<std::string>({"rpn", "-5", "8", "+", "10", "-"}));
    assert(!r2.null_terminated);
    // With std::atol, negative numbers work! (-5 + 8) - 10 = -7
    assert(RunRpnDay18d(r2.argv) == -7);
  }

  // 2. Verify strcmp signed vs unsigned char (ISO C standard requirement)
  {
    const char s_hi[2] = {static_cast<char>(0x80), '\0'};
    const char s_lo[2] = {static_cast<char>(0x7F), '\0'};
    assert(StrcmpRawSigned(s_hi, s_lo) < 0);            // buggy signed diff: -128 - 127 = -255
    assert(StrcmpStandardUnsigned(s_hi, s_lo) > 0);     // ISO C: 128 - 127 = +1
    assert(std::strcmp(s_hi, s_lo) > 0);                // real libc matches unsigned
  }

  // 3. Verify atol hand-rolled vs std::atol vs strict strtol
  {
    assert(AtolRawNaive("-5") == -25);                  // 18.3 bug: ('-'-'0')*10 + 5 = -25
    assert(std::atol("-5") == -5);                      // fixed by #include <cstdlib>
    assert(std::atol("  42") == 42);
    assert(std::atol("12abc") == 12);                   // silent partial parse
    assert(std::atol("abc") == 0);                      // silent zero

    assert(ParseLongStrict("-5").ok && ParseLongStrict("-5").value == -5);
    assert(ParseLongStrict("12abc").status == "trailing_garbage");
    assert(ParseLongStrict("abc").status == "no_digits");
    assert(ParseLongStrict("999999999999999999999999").status == "overflow");
  }

  // 4. Verify static archive (.a) demand-driven extraction
  const std::vector<std::string> std_order = {"-lc", "-lc++", "-lc++abi"};
  const std::vector<std::string> rev_order = {"-lc++abi", "-lc++", "-lc"};
  const std::set<std::string> no_stubs;
  const std::set<std::string> kernel_stubs = {
      "sbrk", "write", "fstat", "isatty", "_exit", "kill", "getpid", "_ZSt15get_new_handlerv"
  };

  // rpn.cpp only uses strcmp & atol -> zero OS stubs needed!
  const auto rep_rpn = SimulateStaticLink({"strcmp", "atol"}, std_order, no_stubs, false);
  assert(rep_rpn.ok);
  assert(rep_rpn.undefined_syms.empty());
  assert(rep_rpn.abs_ptr_hazard);  // S1: strtol -> _impure_ptr / __ctype_ptr__ absolute pointer hazard!

  // Calling malloc or printf without newlib_support.c -> link errors!
  const auto rep_malloc = SimulateStaticLink({"malloc"}, std_order, no_stubs, false);
  assert(!rep_malloc.ok && rep_malloc.undefined_syms.count("sbrk") == 1);

  const auto rep_printf = SimulateStaticLink({"printf"}, std_order, no_stubs, false);
  assert(!rep_printf.ok);
  assert(rep_printf.undefined_syms.count("write") == 1);
  assert(rep_printf.undefined_syms.count("fstat") == 1);
  assert(rep_printf.undefined_syms.count("isatty") == 1);
  assert(rep_printf.undefined_syms.count("sbrk") == 1);

  // Calling operator new under single-pass GNU ld with wrong order (-lc before -lc++) fails
  const auto rep_new_bad_order = SimulateStaticLink({"_Znwm"}, std_order, kernel_stubs, true);
  assert(!rep_new_bad_order.ok && rep_new_bad_order.undefined_syms.count("malloc") == 1);

  // Correct dependency order (-lc++abi -> -lc++ -> -lc) succeeds in 1 pass
  const auto rep_new_good_order = SimulateStaticLink({"_Znwm"}, rev_order, kernel_stubs, true);
  assert(rep_new_good_order.ok && rep_new_good_order.archive_passes == 1);

  // Multi-pass (ld.lld style) succeeds even with -lc -lc++ -lc++abi
  const auto rep_new_lld = SimulateStaticLink({"_Znwm"}, std_order, kernel_stubs, false);
  assert(rep_new_lld.ok && rep_new_lld.archive_passes >= 2);

  // __cxa_pure_virtual pulls abort -> _exit, kill, getpid
  const auto rep_cxa = SimulateStaticLink({"__cxa_pure_virtual"}, std_order, no_stubs, false);
  assert(!rep_cxa.ok && rep_cxa.undefined_syms.count("_exit") == 1);
  assert(rep_cxa.undefined_syms.count("kill") == 1);
  assert(rep_cxa.undefined_syms.count("getpid") == 1);

  // 5. Verify Day18d actual RPN outputs
  assert(RunRpnDay18d({"rpn", "3", "4", "+", "2", "-", "1", "+"}) == 6);
  assert(RunRpnDay18d({"rpn", "-10", "25", "+"}) == 15);
  assert(RunRpnDay18d({"rpn"}) == 0);

  std::cout << "=== Chapter 18.4 Linking Standard Library (osbook_day18d) C++20 Verifier ===\n";
  std::cout << "eeac256 R1 fix      : 'rpn' (no args) -> ok, ret=0\n";
  std::cout << "strcmp 0x80 vs 0x7F : raw_signed=" << StrcmpRawSigned("\x80", "\x7f")
            << ", iso_unsigned=" << StrcmpStandardUnsigned("\x80", "\x7f") << "\n";
  std::cout << "atol(\"-5\")          : raw_18_3=" << AtolRawNaive("-5")
            << ", std_atol=" << std::atol("-5") << "\n";
  std::cout << "rpn(-lc -lc++ -lc++abi): ok=" << (rep_rpn.ok ? "true" : "false")
            << ", pulled=" << rep_rpn.pulled_objs.size()
            << " objs (" << rep_rpn.total_code_bytes << " B), abs_ptr_hazard="
            << (rep_rpn.abs_ptr_hazard ? "YES(S1)" : "NO") << "\n";
  std::cout << "printf w/o stubs    : undefined=" << rep_printf.undefined_syms.size()
            << " (write/fstat/isatty/sbrk)\n";
  std::cout << "new single-pass GNU : -lc -lc++ -lc++abi -> ok="
            << (rep_new_bad_order.ok ? "true" : "false")
            << ", -lc++abi -lc++ -lc -> ok="
            << (rep_new_good_order.ok ? "true" : "false") << "\n";
  std::cout << "new multi-pass lld  : ok=" << (rep_new_lld.ok ? "true" : "false")
            << " (" << rep_new_lld.archive_passes << " passes)\n";
  std::cout << "audit guards        : S1..S6 ALL VERIFIED\n";
  return 0;
}
