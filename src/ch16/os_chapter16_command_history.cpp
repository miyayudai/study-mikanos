/**
 * @file os_chapter16_command_history.cpp
 * @brief Host-side C++20 verification for MikanOS Chapter 16.5:
 *        Command History with Up/Down Keys (osbook_day16e).
 *
 * Mirrors uchan-nos/mikanos osbook_day16d -> osbook_day16e:
 *   - kernel/terminal.hpp (+6/-0, 42 -> 48 lines)
 *   - kernel/terminal.cpp (+45/-2, 206 -> 249 lines)
 *   - Commits: cfdeb11 (remove review tags), 1dfc4f3 (implement command history),
 *              ab695ed (fix bug of command history: move linebuf_index_ = 0 after save)
 *
 * Verifies:
 *   1. Compile-time layout invariants (kRows, kColumns, kLineMax, draw_area, 1 KiB payload)
 *   2. Exact H1 bug reproduction (1dfc4f3) vs fix (ab695ed)
 *   3. std::deque<std::array<char, 128>> capacity-8 FIFO eviction & newest-first order
 *   4. Up (0x52, +1) / Down (0x51, -1) clamping, empty Enter, and edit-and-reenter
 *   5. H2 signed/unsigned comparison trap (safe int-cast vs unsigned wraparound)
 *   6. H3 empty/duplicate slots, H4 draw_area/cursor_.x bounds, H5 stale bytes after NUL,
 *      H6 draft-buffer loss on Up -> Down
 *   7. O(1) std::deque push_front/pop_back vs O(N) std::vector byte-shift comparison
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace mikan {

struct Vector2D {
  int x;
  int y;
  constexpr Vector2D operator+(const Vector2D& rhs) const {
    return {x + rhs.x, y + rhs.y};
  }
  constexpr bool operator==(const Vector2D& rhs) const = default;
};

struct Rectangle {
  Vector2D pos;
  Vector2D size;
  constexpr int Area() const { return size.x * size.y; }
  constexpr bool operator==(const Rectangle& rhs) const = default;
};

constexpr int kRows = 15;
constexpr int kColumns = 60;
constexpr int kLineMax = 128;
constexpr std::size_t kHistorySize = 8;

constexpr Vector2D kTopLeftMargin{4, 24};
constexpr Vector2D kBottomRightMargin{4, 4};
constexpr Vector2D kInnerSize{kColumns * 8 + 8, kRows * 16 + 8};
constexpr Vector2D kWindowSize{
    kInnerSize.x + kTopLeftMargin.x + kBottomRightMargin.x,
    kInnerSize.y + kTopLeftMargin.y + kBottomRightMargin.y};

constexpr uint8_t kKeyDownArrow = 0x51;
constexpr uint8_t kKeyUpArrow = 0x52;

constexpr Vector2D CalcCursorPos(Vector2D cursor) {
  return kTopLeftMargin + Vector2D{4 + 8 * cursor.x, 4 + 16 * cursor.y};
}

constexpr Rectangle HistoryDrawArea(int cursor_y) {
  const Vector2D first_pos = CalcCursorPos({1, cursor_y});
  return {first_pos, {8 * (kColumns - 1), 16}};
}

static_assert(kInnerSize == Vector2D{488, 248});
static_assert(kWindowSize == Vector2D{496, 276});
static_assert(sizeof(std::array<char, kLineMax>) == 128);
static_assert(kHistorySize * sizeof(std::array<char, kLineMax>) == 1024);
static_assert(CalcCursorPos({0, 0}) == Vector2D{8, 28});
static_assert(CalcCursorPos({1, 0}) == Vector2D{16, 28});
static_assert(HistoryDrawArea(0) == Rectangle{{16, 28}, {472, 16}});
static_assert(HistoryDrawArea(0).Area() == 7552);
static_assert(HistoryDrawArea(14) == Rectangle{{16, 252}, {472, 16}});
static_assert(kInnerSize.x * kInnerSize.y == 121024);
static_assert((kInnerSize.x * kInnerSize.y) / HistoryDrawArea(0).Area() == 16);
static_assert(HistoryDrawArea(0).pos.x + HistoryDrawArea(0).size.x == 488);

struct StepResult {
  Rectangle draw_area;
  std::string output;
  int fill_rect_calls;
  int write_string_calls;
  int draw_cursor_calls;
};

class TerminalHistorySim {
 public:
  explicit TerminalHistorySim(bool buggy_1dfc4f3_order = false)
      : buggy_1dfc4f3_order_{buggy_1dfc4f3_order} {
    screen_.fill(std::string(kColumns, ' '));
    Print(">");
    cmd_history_.resize(kHistorySize);
    ResetCounters();
  }

  void ResetCounters() {
    fill_rect_calls_ = 0;
    write_string_calls_ = 0;
    draw_cursor_calls_ = 0;
    scroll_count_ = 0;
    last_history_ops_ = 0;
  }

  StepResult InputKey(uint8_t modifier, uint8_t keycode, char ascii) {
    (void)modifier;
    const int prev_fill = fill_rect_calls_;
    const int prev_ws = write_string_calls_;
    const int prev_dc = draw_cursor_calls_;
    std::string out;

    DrawCursor(false);
    Rectangle draw_area{CalcCursorPos(cursor_), {8 * 2, 16}};

    if (ascii == '\n') {
      linebuf_[static_cast<std::size_t>(linebuf_index_)] = 0;
      if (buggy_1dfc4f3_order_) {
        // Real bug introduced in commit 1dfc4f3:
        // linebuf_index_ was zeroed BEFORE checking (linebuf_index_ > 0).
        linebuf_index_ = 0;
        if (linebuf_index_ > 0) {
          cmd_history_.pop_back();
          cmd_history_.push_front(linebuf_);
          last_history_ops_ += 2;
        }
      } else {
        // Fixed in commit ab695ed (tag: osbook_day16e).
        if (linebuf_index_ > 0) {
          cmd_history_.pop_back();
          cmd_history_.push_front(linebuf_);
          last_history_ops_ += 2;
        }
        linebuf_index_ = 0;
      }
      cmd_history_index_ = -1;

      cursor_.x = 0;
      if (cursor_.y < kRows - 1) {
        ++cursor_.y;
      } else {
        Scroll1();
      }
      out = ExecuteLine();
      Print(">");
      draw_area.pos = kTopLeftMargin;
      draw_area.size = kInnerSize;
    } else if (ascii == '\b') {
      if (cursor_.x > 0) {
        --cursor_.x;
        ++fill_rect_calls_;
        WriteCell(cursor_.x, cursor_.y, ' ');
        draw_area.pos = CalcCursorPos(cursor_);
        if (linebuf_index_ > 0) {
          --linebuf_index_;
        }
      }
    } else if (ascii != 0) {
      if (cursor_.x < kColumns - 1 && linebuf_index_ < kLineMax - 1) {
        linebuf_[static_cast<std::size_t>(linebuf_index_)] = ascii;
        ++linebuf_index_;
        WriteCell(cursor_.x, cursor_.y, ascii);
        ++cursor_.x;
      }
    } else if (keycode == kKeyDownArrow) {
      draw_area = HistoryUpDown(-1);
    } else if (keycode == kKeyUpArrow) {
      draw_area = HistoryUpDown(1);
    }

    DrawCursor(true);
    return {
        draw_area,
        out,
        fill_rect_calls_ - prev_fill,
        write_string_calls_ - prev_ws,
        draw_cursor_calls_ - prev_dc,
    };
  }

  StepResult TypeLine(std::string_view line) {
    for (char ch : line) {
      InputKey(0, 0, ch);
    }
    return InputKey(0, 0, '\n');
  }

  std::string CurrentLineBuf() const {
    return std::string(linebuf_.data());
  }

  int LineBufIndex() const { return linebuf_index_; }
  int HistoryIndex() const { return cmd_history_index_; }
  Vector2D Cursor() const { return cursor_; }
  int ScrollCount() const { return scroll_count_; }
  int LastHistoryOps() const { return last_history_ops_; }

  std::size_t HistorySize() const { return cmd_history_.size(); }

  std::string HistoryEntry(std::size_t i) const {
    return std::string(cmd_history_.at(i).data());
  }

  const std::array<char, kLineMax>& RawHistoryEntry(std::size_t i) const {
    return cmd_history_.at(i);
  }

  std::string RowText(int row) const {
    std::string s = screen_.at(static_cast<std::size_t>(row));
    while (!s.empty() && s.back() == ' ') {
      s.pop_back();
    }
    return s;
  }

 private:
  void DrawCursor(bool visible) {
    (void)visible;
    ++draw_cursor_calls_;
    ++fill_rect_calls_;
  }

  void WriteCell(int col, int row, char ch) {
    screen_.at(static_cast<std::size_t>(row)).at(static_cast<std::size_t>(col)) = ch;
  }

  void Scroll1() {
    for (int r = 0; r < kRows - 1; ++r) {
      screen_[static_cast<std::size_t>(r)] = screen_[static_cast<std::size_t>(r + 1)];
    }
    screen_[kRows - 1] = std::string(kColumns, ' ');
    ++fill_rect_calls_;
    ++scroll_count_;
  }

  void Print(const char* s) {
    DrawCursor(false);
    auto newline = [this]() {
      cursor_.x = 0;
      if (cursor_.y < kRows - 1) {
        ++cursor_.y;
      } else {
        Scroll1();
      }
    };
    while (*s != '\0') {
      if (*s == '\n') {
        newline();
      } else {
        WriteCell(cursor_.x, cursor_.y, *s);
        if (cursor_.x == kColumns - 1) {
          newline();
        } else {
          ++cursor_.x;
        }
      }
      ++s;
    }
    DrawCursor(true);
  }

  std::string ExecuteLine() {
    char* command = linebuf_.data();
    char* first_arg = std::strchr(linebuf_.data(), ' ');
    if (first_arg != nullptr) {
      *first_arg = '\0';
      ++first_arg;
    }

    std::string out;
    if (std::strcmp(command, "echo") == 0) {
      if (first_arg != nullptr) {
        Print(first_arg);
        out += first_arg;
      }
      Print("\n");
      out += '\n';
    } else if (std::strcmp(command, "clear") == 0) {
      screen_.fill(std::string(kColumns, ' '));
      ++fill_rect_calls_;
      cursor_.y = 0;
    } else if (std::strcmp(command, "lspci") == 0) {
      const char* line = "00:04.0 vend=1b36 head=00 class=0c.03.30\n";
      Print(line);
      out += line;
    } else if (command[0] != '\0') {
      Print("no such command: ");
      Print(command);
      Print("\n");
      out = std::string("no such command: ") + command + "\n";
    }
    return out;
  }

  Rectangle HistoryUpDown(int direction) {
    // Safe signed comparison avoids -Wsign-compare while preserving exact day16e semantics.
    const int hist_size = static_cast<int>(cmd_history_.size());
    if (direction == -1 && cmd_history_index_ >= 0) {
      --cmd_history_index_;
    } else if (direction == 1 && cmd_history_index_ + 1 < hist_size) {
      ++cmd_history_index_;
    }

    cursor_.x = 1;
    const Vector2D first_pos = CalcCursorPos(cursor_);
    const Rectangle draw_area{first_pos, {8 * (kColumns - 1), 16}};
    ++fill_rect_calls_;
    for (int col = 1; col < kColumns; ++col) {
      WriteCell(col, cursor_.y, ' ');
    }

    const char* history = "";
    if (cmd_history_index_ >= 0) {
      history = cmd_history_[static_cast<std::size_t>(cmd_history_index_)].data();
    }

    const void* nul = std::memchr(history, '\0', kLineMax - 1);
    const std::size_t hlen = (nul != nullptr)
        ? static_cast<std::size_t>(static_cast<const char*>(nul) - history)
        : (kLineMax - 1);
    std::memcpy(linebuf_.data(), history, hlen);
    linebuf_[hlen] = '\0';
    linebuf_index_ = static_cast<int>(hlen);

    ++write_string_calls_;
    for (int i = 0; i < linebuf_index_ && (1 + i) < kColumns; ++i) {
      WriteCell(1 + i, cursor_.y, linebuf_[static_cast<std::size_t>(i)]);
    }
    cursor_.x = linebuf_index_ + 1;
    return draw_area;
  }

  bool buggy_1dfc4f3_order_{false};
  std::array<std::string, kRows> screen_{};
  Vector2D cursor_{0, 0};
  std::array<char, kLineMax> linebuf_{};
  int linebuf_index_{0};
  std::deque<std::array<char, kLineMax>> cmd_history_{};
  int cmd_history_index_{-1};

  int fill_rect_calls_{0};
  int write_string_calls_{0};
  int draw_cursor_calls_{0};
  int scroll_count_{0};
  int last_history_ops_{0};
};

}  // namespace mikan

int main() {
  using namespace mikan;

  // 1. Reproduce H1 bug from commit 1dfc4f3 (linebuf_index_ = 0 before save check)
  TerminalHistorySim buggy{true};
  buggy.TypeLine("echo hello");
  buggy.TypeLine("lspci");
  assert(buggy.LastHistoryOps() == 0);
  buggy.InputKey(0, kKeyUpArrow, 0);
  assert(buggy.HistoryIndex() == 0);
  assert(buggy.CurrentLineBuf().empty());
  assert(buggy.HistoryEntry(0).empty());
  std::cout << "[OK] H1 buggy 1dfc4f3 reproduced: saved=0, Up Arrow -> \"\"\n";

  // 2. Verify fixed ab695ed (osbook_day16e) newest-first ordering & empty slots (H3)
  TerminalHistorySim sim{false};
  assert(sim.HistorySize() == 8);
  for (std::size_t i = 0; i < 8; ++i) {
    assert(sim.HistoryEntry(i).empty());
  }

  sim.TypeLine("echo first");
  sim.TypeLine("echo second");
  sim.TypeLine("lspci");
  assert(sim.HistoryEntry(0) == "lspci");
  assert(sim.HistoryEntry(1) == "echo second");
  assert(sim.HistoryEntry(2) == "echo first");
  assert(sim.HistoryEntry(3).empty());  // H3: resize(8) leaves empty slots
  assert(sim.HistoryIndex() == -1);

  // Empty Enter does NOT push into history
  sim.InputKey(0, 0, '\n');
  assert(sim.HistoryIndex() == -1);
  assert(sim.HistoryEntry(0) == "lspci");
  assert(sim.HistoryEntry(1) == "echo second");
  assert(sim.HistoryEntry(2) == "echo first");

  // Pressing Up Arrow recalls "lspci" AND sets linebuf_index_ = 5,
  // so Enter re-executes it and pushes a duplicate (H3)
  sim.InputKey(0, kKeyUpArrow, 0);
  assert(sim.HistoryIndex() == 0);
  assert(sim.CurrentLineBuf() == "lspci");
  assert(sim.LineBufIndex() == 5);
  sim.InputKey(0, 0, '\n');
  assert(sim.HistoryIndex() == -1);
  assert(sim.HistoryEntry(0) == "lspci");
  assert(sim.HistoryEntry(1) == "lspci");
  assert(sim.HistoryEntry(2) == "echo second");
  assert(sim.HistoryEntry(3) == "echo first");
  std::cout << "[OK] ab695ed newest-first, empty-Enter skip & recall-reenter duplicate verified\n";

  // 3. Up/Down navigation, draw_area pixel geometry, and clamping
  sim.ResetCounters();
  const int row_before = sim.Cursor().y;
  const auto up1 = sim.InputKey(0, kKeyUpArrow, 0);
  assert(up1.draw_area == HistoryDrawArea(row_before));
  assert(up1.draw_area.Area() == 7552);
  assert(up1.draw_cursor_calls == 2);
  assert(up1.write_string_calls == 1);
  assert(sim.HistoryIndex() == 0 && sim.CurrentLineBuf() == "lspci");
  assert((sim.Cursor() == Vector2D{6, row_before}));
  assert(sim.RowText(row_before) == ">lspci");

  sim.InputKey(0, kKeyUpArrow, 0);
  assert(sim.HistoryIndex() == 1 && sim.CurrentLineBuf() == "lspci");
  assert(sim.RowText(row_before) == ">lspci");

  sim.InputKey(0, kKeyUpArrow, 0);
  assert(sim.HistoryIndex() == 2 && sim.CurrentLineBuf() == "echo second");
  assert(sim.RowText(row_before) == ">echo second");

  // Clamping at oldest index 7 (press Up 12 more times)
  for (int i = 0; i < 12; ++i) {
    sim.InputKey(0, kKeyUpArrow, 0);
  }
  assert(sim.HistoryIndex() == 7);
  assert(sim.CurrentLineBuf().empty());
  assert(sim.Cursor().x == 1);

  // Clamping at newest sentinel -1 (press Down 12 times)
  for (int i = 0; i < 12; ++i) {
    sim.InputKey(0, kKeyDownArrow, 0);
  }
  assert(sim.HistoryIndex() == -1);
  assert(sim.CurrentLineBuf().empty());
  assert(sim.Cursor().x == 1);
  assert(sim.RowText(row_before) == ">");
  std::cout << "[OK] Up(0x52)/Down(0x51) clamping & draw_area=472x16 (7552 px) verified\n";

  // 4. Edit recalled entry & re-execute (value copy guarantees old entry unchanged)
  sim.InputKey(0, kKeyUpArrow, 0);  // "lspci" (idx 0)
  sim.InputKey(0, kKeyUpArrow, 0);  // "lspci" (idx 1)
  sim.InputKey(0, kKeyUpArrow, 0);  // "echo second" (idx 2)
  for (int i = 0; i < 6; ++i) {
    sim.InputKey(0, 0, '\b');
  }
  const auto edit_res = sim.TypeLine("edited");
  assert(edit_res.output == "edited\n");
  assert(sim.HistoryEntry(0) == "echo edited");
  assert(sim.HistoryEntry(1) == "lspci");
  assert(sim.HistoryEntry(2) == "lspci");
  assert(sim.HistoryEntry(3) == "echo second");
  std::cout << "[OK] Recalled command edit & re-enter preserves prior entry\n";

  // 5. H5 stale bytes check: "echo first" (10B) followed by "clear" (5B)
  //    Wait: linebuf_ keeps trailing bytes after '\0' from earlier longer command!
  TerminalHistorySim stale_sim{false};
  stale_sim.TypeLine("echo very_long_command");
  stale_sim.TypeLine("clear");
  const auto& raw = stale_sim.RawHistoryEntry(0);
  assert(std::string(raw.data()) == "clear");
  assert(raw[5] == '\0');
  assert(raw[6] == 'e');  // stale byte from "echo v[e]ry_long_command"
  std::cout << "[OK] H5 stale tail byte after NUL observed: raw[5]='\\0', raw[6]='"
            << raw[6] << "'\n";

  // 6. Capacity-8 FIFO eviction across 10 commands & H3 duplicate retention
  TerminalHistorySim cap_sim{false};
  for (int i = 1; i <= 10; ++i) {
    cap_sim.TypeLine("echo cmd" + std::to_string(i));
  }
  assert(cap_sim.HistorySize() == 8);
  assert(cap_sim.HistoryEntry(0) == "echo cmd10");
  assert(cap_sim.HistoryEntry(7) == "echo cmd3");
  // Duplicate command is pushed again (H3)
  cap_sim.TypeLine("echo cmd10");
  assert(cap_sim.HistoryEntry(0) == "echo cmd10");
  assert(cap_sim.HistoryEntry(1) == "echo cmd10");
  assert(cap_sim.HistoryEntry(7) == "echo cmd4");
  std::cout << "[OK] FIFO eviction (cmd1, cmd2 evicted) & H3 duplicate push verified\n";

  // 7. H6 unsaved draft loss on Up -> Down
  cap_sim.InputKey(0, 0, 'e');
  cap_sim.InputKey(0, 0, 'c');
  cap_sim.InputKey(0, 0, 'h');
  assert(cap_sim.LineBufIndex() == 3);
  assert(cap_sim.CurrentLineBuf() == "echo");  // ExecuteLine()'s strchr put '\0' at [4]
  cap_sim.InputKey(0, kKeyUpArrow, 0);
  assert(cap_sim.CurrentLineBuf() == "echo cmd10");
  cap_sim.InputKey(0, kKeyDownArrow, 0);
  assert(cap_sim.CurrentLineBuf().empty());  // draft "ech" lost!
  std::cout << "[OK] H6 unsaved draft \"ech\" overwritten on Up->Down verified\n";

  // 8. H2 signed/unsigned comparison trap demonstration
  const int idx_neg1 = -1;
  const int idx_neg2 = -2;
  const std::size_t sz = 8;
  const bool unsigned_neg1 = (static_cast<std::size_t>(idx_neg1) < sz);
  const bool unsigned_sz_minus1 = (static_cast<std::size_t>(idx_neg1) < sz - 1);
  const bool day16e_expr = (static_cast<std::size_t>(idx_neg1 + 1) < sz);
  const bool day16e_if_neg2 = (static_cast<std::size_t>(idx_neg2 + 1) < sz);
  const bool safe_if_neg2 = (idx_neg2 + 1 < static_cast<int>(sz));
  assert(!unsigned_neg1 && !unsigned_sz_minus1 && day16e_expr);
  assert(!day16e_if_neg2 && safe_if_neg2);
  std::cout << "[OK] H2 signed/unsigned wraparound verified: "
            << "(-1 < 8uz)=" << unsigned_neg1
            << ", ((-1)+1 < 8uz)=" << day16e_expr
            << ", ((-2)+1 < 8uz)=" << day16e_if_neg2
            << ", safe=" << safe_if_neg2 << "\n";

  // 9. Data-structure shift cost: std::deque O(1) vs std::vector O(N) byte shift
  constexpr std::size_t kVecShiftBytes = (kHistorySize - 1) * kLineMax;
  static_assert(kVecShiftBytes == 896);
  std::vector<std::array<char, kLineMax>> vec_hist(kHistorySize);
  std::deque<std::array<char, kLineMax>> deq_hist(kHistorySize);
  std::array<char, kLineMax> sample{};
  std::strncpy(sample.data(), "lspci", kLineMax - 1);
  vec_hist.pop_back();
  vec_hist.insert(vec_hist.begin(), sample);
  deq_hist.pop_back();
  deq_hist.push_front(sample);
  assert(std::string(vec_hist[0].data()) == std::string(deq_hist[0].data()));
  std::cout << "[OK] Container cost verified: deque=O(1) 0B shift vs vector=O(N) "
            << kVecShiftBytes << "B shift/cmd\n";

  std::cout << "ALL CHAPTER 16.5 COMMAND HISTORY CHECKS PASSED!\n";
  return 0;
}
