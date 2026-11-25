/**
 * @file TerminalCanvas.cpp
 * @brief The header file of SubrosaDG terminal screen, white-theme palette, Braille canvas, and box primitives.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2026-11-24
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_TERMINAL_CANVAS_CPP_
#define SUBROSA_DG_TERMINAL_CANVAS_CPP_

#include <sys/ioctl.h>
#include <sys/types.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace SubrosaDG {

inline constexpr std::string_view kAnsiReset{"\033[0m"};

enum class ColorModeEnum : std::uint8_t {
  None,
  Ansi16,
  Ansi256,
  TrueColor,
};

struct RgbColor {
  std::uint8_t r_{0U};
  std::uint8_t g_{0U};
  std::uint8_t b_{0U};
  std::uint8_t ansi256_{0U};
  std::uint8_t ansi16_{30U};

  [[nodiscard]] constexpr bool operator==(const RgbColor& other) const = default;
};

struct TerminalPalette {
  // Light/white scientific theme inspired by btop's Flexoki-Light and Whiteout themes.
  static constexpr RgbColor kCanvasBg{.r_ = 255U, .g_ = 255U, .b_ = 255U, .ansi256_ = 231U, .ansi16_ = 107U};
  static constexpr RgbColor kInkFg{.r_ = 31U, .g_ = 35U, .b_ = 40U, .ansi256_ = 235U, .ansi16_ = 30U};
  static constexpr RgbColor kTitleFg{.r_ = 15U, .g_ = 23U, .b_ = 42U, .ansi256_ = 233U, .ansi16_ = 30U};
  static constexpr RgbColor kMutedFg{.r_ = 87U, .g_ = 96U, .b_ = 106U, .ansi256_ = 241U, .ansi16_ = 90U};
  static constexpr RgbColor kSubtleFg{.r_ = 124U, .g_ = 134U, .b_ = 148U, .ansi256_ = 244U, .ansi16_ = 90U};
  static constexpr RgbColor kDividerFg{.r_ = 148U, .g_ = 163U, .b_ = 184U, .ansi256_ = 247U, .ansi16_ = 37U};
  static constexpr RgbColor kGridFg{.r_ = 203U, .g_ = 213U, .b_ = 225U, .ansi256_ = 252U, .ansi16_ = 37U};
  static constexpr RgbColor kHighlightFg{.r_ = 29U, .g_ = 95U, .b_ = 167U, .ansi256_ = 25U, .ansi16_ = 34U};

  // Distinct per-panel accent border colors (signature btop modular hierarchy).
  static constexpr RgbColor kBoxHeader{.r_ = 32U, .g_ = 94U, .b_ = 166U, .ansi256_ = 25U, .ansi16_ = 34U};
  static constexpr RgbColor kBoxResidual{.r_ = 14U, .g_ = 116U, .b_ = 144U, .ansi256_ = 30U, .ansi16_ = 36U};
  static constexpr RgbColor kBoxThroughput{.r_ = 37U, .g_ = 99U, .b_ = 235U, .ansi256_ = 27U, .ansi16_ = 34U};
  static constexpr RgbColor kBoxVariables{.r_ = 94U, .g_ = 64U, .b_ = 157U, .ansi256_ = 61U, .ansi16_ = 35U};
  static constexpr RgbColor kBoxStats{.r_ = 21U, .g_ = 128U, .b_ = 61U, .ansi256_ = 28U, .ansi16_ = 32U};
  static constexpr RgbColor kBoxPipeline{.r_ = 166U, .g_ = 93U, .b_ = 31U, .ansi256_ = 130U, .ansi16_ = 33U};

  // Semantic status colors (WCAG AA+ contrast on pure white).
  static constexpr RgbColor kGoodFg{.r_ = 21U, .g_ = 128U, .b_ = 61U, .ansi256_ = 28U, .ansi16_ = 32U};
  static constexpr RgbColor kWarnFg{.r_ = 180U, .g_ = 83U, .b_ = 9U, .ansi256_ = 130U, .ansi16_ = 33U};
  static constexpr RgbColor kBadFg{.r_ = 190U, .g_ = 18U, .b_ = 60U, .ansi256_ = 160U, .ansi16_ = 31U};

  // Soft-tinted phase pill backgrounds and foregrounds.
  static constexpr RgbColor kBadgeMeshFg{.r_ = 3U, .g_ = 105U, .b_ = 161U, .ansi256_ = 25U, .ansi16_ = 34U};
  static constexpr RgbColor kBadgeMeshBg{.r_ = 224U, .g_ = 242U, .b_ = 254U, .ansi256_ = 195U, .ansi16_ = 106U};
  static constexpr RgbColor kBadgeSolveFg{.r_ = 21U, .g_ = 128U, .b_ = 61U, .ansi256_ = 28U, .ansi16_ = 32U};
  static constexpr RgbColor kBadgeSolveBg{.r_ = 220U, .g_ = 252U, .b_ = 231U, .ansi256_ = 194U, .ansi16_ = 102U};
  static constexpr RgbColor kBadgeViewFg{.r_ = 180U, .g_ = 83U, .b_ = 9U, .ansi256_ = 130U, .ansi16_ = 33U};
  static constexpr RgbColor kBadgeViewBg{.r_ = 254U, .g_ = 243U, .b_ = 199U, .ansi256_ = 230U, .ansi16_ = 103U};
  static constexpr RgbColor kBadgeDoneFg{.r_ = 4U, .g_ = 120U, .b_ = 87U, .ansi256_ = 29U, .ansi16_ = 32U};
  static constexpr RgbColor kBadgeDoneBg{.r_ = 209U, .g_ = 250U, .b_ = 229U, .ansi256_ = 194U, .ansi16_ = 102U};
  static constexpr RgbColor kBadgeFailFg{.r_ = 190U, .g_ = 18U, .b_ = 60U, .ansi256_ = 160U, .ansi16_ = 31U};
  static constexpr RgbColor kBadgeFailBg{.r_ = 255U, .g_ = 228U, .b_ = 230U, .ansi256_ = 224U, .ansi16_ = 101U};

  // High-contrast ink curve colors on white background.
  static constexpr RgbColor kVarRho{.r_ = 214U, .g_ = 40U, .b_ = 57U, .ansi256_ = 160U, .ansi16_ = 31U};
  static constexpr RgbColor kVarRhoU{.r_ = 29U, .g_ = 99U, .b_ = 220U, .ansi256_ = 26U, .ansi16_ = 34U};
  static constexpr RgbColor kVarRhoV{.r_ = 21U, .g_ = 128U, .b_ = 61U, .ansi256_ = 28U, .ansi16_ = 32U};
  static constexpr RgbColor kVarRhoW{.r_ = 194U, .g_ = 89U, .b_ = 0U, .ansi256_ = 166U, .ansi16_ = 33U};
  static constexpr RgbColor kVarEnergy{.r_ = 139U, .g_ = 47U, .b_ = 201U, .ansi256_ = 92U, .ansi16_ = 35U};

  // Smooth 3-stop meter & graph gradients calibrated for white paper background.
  static constexpr RgbColor kMeterLow{.r_ = 21U, .g_ = 128U, .b_ = 61U, .ansi256_ = 28U, .ansi16_ = 32U};
  static constexpr RgbColor kMeterMid{.r_ = 202U, .g_ = 138U, .b_ = 4U, .ansi256_ = 172U, .ansi16_ = 33U};
  static constexpr RgbColor kMeterHigh{.r_ = 220U, .g_ = 38U, .b_ = 38U, .ansi256_ = 160U, .ansi16_ = 31U};

  static constexpr RgbColor kSolveGradStart{.r_ = 37U, .g_ = 99U, .b_ = 235U, .ansi256_ = 27U, .ansi16_ = 34U};
  static constexpr RgbColor kSolveGradMid{.r_ = 8U, .g_ = 145U, .b_ = 178U, .ansi256_ = 31U, .ansi16_ = 36U};
  static constexpr RgbColor kSolveGradEnd{.r_ = 22U, .g_ = 163U, .b_ = 74U, .ansi256_ = 28U, .ansi16_ = 32U};

  static constexpr RgbColor kViewGradStart{.r_ = 217U, .g_ = 119U, .b_ = 6U, .ansi256_ = 172U, .ansi16_ = 33U};
  static constexpr RgbColor kViewGradMid{.r_ = 13U, .g_ = 148U, .b_ = 136U, .ansi256_ = 30U, .ansi16_ = 36U};
  static constexpr RgbColor kViewGradEnd{.r_ = 22U, .g_ = 163U, .b_ = 74U, .ansi256_ = 28U, .ansi16_ = 32U};

  static constexpr RgbColor kSpeedGradBot{.r_ = 96U, .g_ = 165U, .b_ = 250U, .ansi256_ = 75U, .ansi16_ = 34U};
  static constexpr RgbColor kSpeedGradMid{.r_ = 2U, .g_ = 132U, .b_ = 199U, .ansi256_ = 32U, .ansi16_ = 36U};
  static constexpr RgbColor kSpeedGradTop{.r_ = 15U, .g_ = 118U, .b_ = 110U, .ansi256_ = 29U, .ansi16_ = 32U};

  static void appendUint8(std::string& buffer, const std::uint8_t value) {
    if (value >= 100U) {
      buffer.push_back(static_cast<char>('0' + value / 100U));
      buffer.push_back(static_cast<char>('0' + (value / 10U) % 10U));
      buffer.push_back(static_cast<char>('0' + value % 10U));
    } else if (value >= 10U) {
      buffer.push_back(static_cast<char>('0' + value / 10U));
      buffer.push_back(static_cast<char>('0' + value % 10U));
    } else {
      buffer.push_back(static_cast<char>('0' + value));
    }
  }

  [[nodiscard]] static std::uint8_t quantizeRgbTo256(const std::uint8_t r, const std::uint8_t g, const std::uint8_t b) {
    const unsigned int r6 = (static_cast<unsigned int>(r) * 5U + 127U) / 255U;
    const unsigned int g6 = (static_cast<unsigned int>(g) * 5U + 127U) / 255U;
    const unsigned int b6 = (static_cast<unsigned int>(b) * 5U + 127U) / 255U;
    return static_cast<std::uint8_t>(16U + 36U * r6 + 6U * g6 + b6);
  }

  [[nodiscard]] static RgbColor interpolate3Stop(const double t_raw, const RgbColor& start, const RgbColor& mid,
                                                 const RgbColor& end) {
    const double t = std::clamp(t_raw, 0.0, 1.0);
    const RgbColor& a = (t <= 0.5) ? start : mid;
    const RgbColor& b = (t <= 0.5) ? mid : end;
    const double local = (t <= 0.5) ? (t * 2.0) : ((t - 0.5) * 2.0);
    const std::uint8_t r = static_cast<std::uint8_t>(
        std::clamp(std::lround(static_cast<double>(a.r_) + local * static_cast<double>(b.r_ - a.r_)), 0L, 255L));
    const std::uint8_t g = static_cast<std::uint8_t>(
        std::clamp(std::lround(static_cast<double>(a.g_) + local * static_cast<double>(b.g_ - a.g_)), 0L, 255L));
    const std::uint8_t bl = static_cast<std::uint8_t>(
        std::clamp(std::lround(static_cast<double>(a.b_) + local * static_cast<double>(b.b_ - a.b_)), 0L, 255L));
    std::uint8_t ansi16 = end.ansi16_;
    if (t < 0.34) {
      ansi16 = start.ansi16_;
    } else if (t < 0.67) {
      ansi16 = mid.ansi16_;
    }
    const std::uint8_t ansi256 = TerminalPalette::quantizeRgbTo256(r, g, bl);
    return RgbColor{.r_ = r, .g_ = g, .b_ = bl, .ansi256_ = ansi256, .ansi16_ = ansi16};
  }

  static void appendColor(std::string& buffer, const RgbColor& color, const ColorModeEnum mode, const bool is_bg) {
    if (mode == ColorModeEnum::None) {
      return;
    }
    if (mode == ColorModeEnum::TrueColor) {
      buffer.append(is_bg ? "\033[48;2;" : "\033[38;2;");
      TerminalPalette::appendUint8(buffer, color.r_);
      buffer.push_back(';');
      TerminalPalette::appendUint8(buffer, color.g_);
      buffer.push_back(';');
      TerminalPalette::appendUint8(buffer, color.b_);
      buffer.push_back('m');
    } else if (mode == ColorModeEnum::Ansi256) {
      buffer.append(is_bg ? "\033[48;5;" : "\033[38;5;");
      TerminalPalette::appendUint8(buffer, color.ansi256_);
      buffer.push_back('m');
    } else {
      buffer.append("\033[");
      TerminalPalette::appendUint8(buffer, color.ansi16_);
      buffer.push_back('m');
    }
  }

  static void appendFg(std::string& buffer, const RgbColor& color, const ColorModeEnum mode) {
    TerminalPalette::appendColor(buffer, color, mode, false);
  }

  static void appendBg(std::string& buffer, const RgbColor& color, const ColorModeEnum mode) {
    TerminalPalette::appendColor(buffer, color, mode, true);
  }

  static void appendBold(std::string& buffer, const ColorModeEnum mode) {
    if (mode != ColorModeEnum::None) {
      buffer.append("\033[1m");
    }
  }

  static void appendNormalWeight(std::string& buffer, const ColorModeEnum mode) {
    if (mode != ColorModeEnum::None) {
      buffer.append("\033[22m");
    }
  }

  static void appendCanvasInit(std::string& buffer, const ColorModeEnum mode) {
    buffer.append(kAnsiReset);
    TerminalPalette::appendBg(buffer, kCanvasBg, mode);
    TerminalPalette::appendFg(buffer, kInkFg, mode);
  }

  static void appendRestoreCanvas(std::string& buffer, const ColorModeEnum mode) {
    if (mode == ColorModeEnum::None) {
      return;
    }
    buffer.append("\033[22m");
    TerminalPalette::appendBg(buffer, kCanvasBg, mode);
    TerminalPalette::appendFg(buffer, kInkFg, mode);
  }
};

struct TerminalScreen {
  static_assert(std::atomic<bool>::is_always_lock_free,
                "TerminalScreen signal recovery requires lock-free std::atomic<bool>.");

  struct Size {
    int width_{80};
    int height_{24};
  };

  static constexpr int kDefaultWidth = 80;
  static constexpr int kDefaultHeight = 24;
  static constexpr std::string_view kEnterAlternateScreen{"\033[?1049h\033[?25l"};
  static constexpr std::string_view kLeaveAlternateScreen{"\033[?2026l\033[?25h\033[0m\033[?1049l"};
  static constexpr std::string_view kSyncOutputBegin{"\033[?2026h"};
  static constexpr std::string_view kSyncOutputEnd{"\033[?2026l"};

  static inline std::atomic<bool> alternate_screen_active{false};
  static inline std::atomic<bool> handlers_installed{false};

  bool active_{false};

  TerminalScreen() = default;
  TerminalScreen(const TerminalScreen&) = delete;
  TerminalScreen& operator=(const TerminalScreen&) = delete;
  TerminalScreen(TerminalScreen&&) = delete;
  TerminalScreen& operator=(TerminalScreen&&) = delete;

  ~TerminalScreen() { this->leave(); }

  [[nodiscard]] static bool envNonEmpty(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0';
  }

  [[nodiscard]] static ColorModeEnum detectColorMode() {
    if (TerminalScreen::envNonEmpty("NO_COLOR")) {
      return ColorModeEnum::None;
    }
    if (const char* colorterm = std::getenv("COLORTERM"); colorterm != nullptr) {
      const std::string_view ct{colorterm};
      if (ct.contains("truecolor") || ct.contains("24bit")) {
        return ColorModeEnum::TrueColor;
      }
    }
    if (TerminalScreen::envNonEmpty("WT_SESSION") || TerminalScreen::envNonEmpty("KITTY_WINDOW_ID") ||
        TerminalScreen::envNonEmpty("WEZTERM_PANE") || TerminalScreen::envNonEmpty("GHOSTTY_RESOURCES_DIR") ||
        TerminalScreen::envNonEmpty("VTE_VERSION") || TerminalScreen::envNonEmpty("KONSOLE_VERSION")) {
      return ColorModeEnum::TrueColor;
    }
    if (const char* term_program = std::getenv("TERM_PROGRAM"); term_program != nullptr) {
      const std::string_view tp{term_program};
      if (tp == "vscode" || tp == "iTerm.app" || tp == "WezTerm" || tp == "ghostty" || tp == "Hyper") {
        return ColorModeEnum::TrueColor;
      }
    }
    if (const char* term = std::getenv("TERM"); term != nullptr) {
      const std::string_view tv{term};
      if (tv.contains("direct") || tv.contains("truecolor") || tv.contains("kitty") || tv.contains("alacritty") ||
          tv.contains("wezterm") || tv.contains("ghostty") || tv.contains("foot")) {
        return ColorModeEnum::TrueColor;
      }
      if (tv.contains("256color")) {
        return ColorModeEnum::Ansi256;
      }
    }
    return ColorModeEnum::Ansi16;
  }

  [[nodiscard]] static bool isInteractiveTerminal() {
    if (::isatty(STDOUT_FILENO) != 1) {
      return false;
    }
    const char* term = std::getenv("TERM");
    return term != nullptr && term[0] != '\0' && std::string_view{term} != "dumb";
  }

  [[nodiscard]] static Size querySize() {
    winsize window_size{};
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &window_size) == 0 && window_size.ws_col > 0 && window_size.ws_row > 0) {
      return Size{.width_ = static_cast<int>(window_size.ws_col), .height_ = static_cast<int>(window_size.ws_row)};
    }
    return Size{.width_ = kDefaultWidth, .height_ = kDefaultHeight};
  }

  static void writeAll(const int fd, const std::string_view data) {
    std::size_t written_total = 0;
    while (written_total < data.size()) {
      const ssize_t written = ::write(fd, data.data() + written_total, data.size() - written_total);
      if (written > 0) {
        written_total += static_cast<std::size_t>(written);
      } else if (written < 0 && errno == EINTR) {
        continue;
      } else {
        break;
      }
    }
  }

  static void restoreOnExit() {
    if (TerminalScreen::alternate_screen_active.exchange(false, std::memory_order_acq_rel)) {
      TerminalScreen::writeAll(STDOUT_FILENO, kLeaveAlternateScreen);
    }
  }

  static void handleTerminationSignal(const int signal_number) {
    if (TerminalScreen::alternate_screen_active.exchange(false, std::memory_order_acq_rel)) {
      TerminalScreen::writeAll(STDOUT_FILENO, kLeaveAlternateScreen);
    }
    std::signal(signal_number, SIG_DFL);
    std::raise(signal_number);
  }

  static void installHandlersOnce() {
    if (!TerminalScreen::handlers_installed.exchange(true, std::memory_order_acq_rel)) {
      std::atexit(TerminalScreen::restoreOnExit);
      std::signal(SIGINT, TerminalScreen::handleTerminationSignal);
      std::signal(SIGTERM, TerminalScreen::handleTerminationSignal);
    }
  }

  void enter() {
    if (this->active_) {
      return;
    }
    TerminalScreen::installHandlersOnce();
    std::cout.flush();
    this->active_ = true;
    TerminalScreen::alternate_screen_active.store(true, std::memory_order_release);
    TerminalScreen::writeAll(STDOUT_FILENO, kEnterAlternateScreen);
  }

  void leave() {
    if (!this->active_) {
      return;
    }
    this->active_ = false;
    if (TerminalScreen::alternate_screen_active.exchange(false, std::memory_order_acq_rel)) {
      TerminalScreen::writeAll(STDOUT_FILENO, kLeaveAlternateScreen);
    }
  }

  [[nodiscard]] bool isActive() const { return this->active_; }

  static void writeFrame(const std::string_view frame) { TerminalScreen::writeAll(STDOUT_FILENO, frame); }
};

struct BrailleCanvas {
  // Unicode Braille (U+2800..U+28FF) bit layout for sub-pixel coordinates (dx in [0, 1], dy in [0, 3]).
  static constexpr std::array<std::array<std::uint8_t, 4>, 2> kDotBits{
      {{{0x01U, 0x02U, 0x04U, 0x40U}}, {{0x08U, 0x10U, 0x20U, 0x80U}}}};

  int width_{0};
  int height_{0};
  std::vector<std::uint8_t> cells_;
  std::vector<std::int8_t> colors_;

  void resizeAndClear(const int width, const int height) {
    this->width_ = std::max(width, 0);
    this->height_ = std::max(height, 0);
    const std::size_t cell_count = static_cast<std::size_t>(this->width_) * static_cast<std::size_t>(this->height_);
    if (this->cells_.size() != cell_count) {
      this->cells_.resize(cell_count);
      this->colors_.resize(cell_count);
    }
    std::ranges::fill(this->cells_, std::uint8_t{0});
    std::ranges::fill(this->colors_, std::int8_t{-1});
  }

  [[nodiscard]] int dotWidth() const { return this->width_ * 2; }

  [[nodiscard]] int dotHeight() const { return this->height_ * 4; }

  void setDot(const int x, const int y, const std::int8_t color_index) {
    if (x < 0 || x >= this->dotWidth() || y < 0 || y >= this->dotHeight()) {
      return;
    }
    const std::size_t index =
        static_cast<std::size_t>(y / 4) * static_cast<std::size_t>(this->width_) + static_cast<std::size_t>(x / 2);
    this->cells_[index] = static_cast<std::uint8_t>(
        this->cells_[index] | kDotBits[static_cast<std::size_t>(x % 2)][static_cast<std::size_t>(y % 4)]);
    this->colors_[index] = std::max(this->colors_[index], color_index);
  }

  void drawVerticalSegment(const int x, const int y0, const int y1, const std::int8_t color_index) {
    const int max_y = this->dotHeight() - 1;
    const int lo = std::clamp(std::min(y0, y1), 0, max_y);
    const int hi = std::clamp(std::max(y0, y1), 0, max_y);
    for (int y = lo; y <= hi; y++) {
      this->setDot(x, y, color_index);
    }
  }

  void drawFilledToBottom(const int x, const int y_top, const std::int8_t color_index) {
    this->drawVerticalSegment(x, y_top, this->dotHeight() - 1, color_index);
  }

  static void appendBrailleUtf8(std::string& buffer, const std::uint8_t mask) {
    // Encode U+2800 | mask directly as 3-byte UTF-8.
    buffer.push_back(static_cast<char>(0xE2U));
    buffer.push_back(static_cast<char>(0xA0U | static_cast<unsigned int>(mask >> 6U)));
    buffer.push_back(static_cast<char>(0x80U | (mask & 0x3FU)));
  }

  void appendRow(std::string& buffer, const int row, const std::span<const RgbColor> palette, const ColorModeEnum mode,
                 const bool draw_grid, const RgbColor& grid_color) const {
    const std::size_t row_offset = static_cast<std::size_t>(row) * static_cast<std::size_t>(this->width_);
    std::int8_t active_color = -2;
    for (int col = 0; col < this->width_; col++) {
      const std::size_t index = row_offset + static_cast<std::size_t>(col);
      const std::uint8_t mask = this->cells_[index];
      if (mask == 0U) {
        if (draw_grid && (col % 2 == 1)) {
          if (active_color != -1) {
            TerminalPalette::appendFg(buffer, grid_color, mode);
            active_color = -1;
          }
          buffer.append("·");
        } else {
          buffer.push_back(' ');
        }
        continue;
      }
      const std::int8_t cell_color = this->colors_[index];
      if (cell_color != active_color) {
        TerminalPalette::appendFg(buffer, palette[static_cast<std::size_t>(cell_color)], mode);
        active_color = cell_color;
      }
      BrailleCanvas::appendBrailleUtf8(buffer, mask);
    }
    if (active_color != -2) {
      TerminalPalette::appendFg(buffer, TerminalPalette::kInkFg, mode);
    }
  }
};

struct TerminalLine {
  std::string& buffer_;
  ColorModeEnum color_mode_;
  int remaining_;

  TerminalLine(std::string& buffer, const ColorModeEnum color_mode, const int width)
      : buffer_(buffer), color_mode_(color_mode), remaining_(std::max(width, 0)) {}

  void appendSpaces(const int count) {
    const int n = std::min(count, this->remaining_);
    if (n > 0) {
      this->buffer_.append(static_cast<std::size_t>(n), ' ');
      this->remaining_ -= n;
    }
  }

  void appendText(const std::string_view text, const RgbColor& color = TerminalPalette::kInkFg, const bool bold = false,
                  const bool ellipsis = true) {
    if (this->remaining_ <= 0 || text.empty()) {
      return;
    }
    if (bold) {
      TerminalPalette::appendBold(this->buffer_, this->color_mode_);
    }
    TerminalPalette::appendFg(this->buffer_, color, this->color_mode_);
    if (std::cmp_less_equal(text.size(), this->remaining_)) {
      this->buffer_.append(text);
      this->remaining_ -= static_cast<int>(text.size());
    } else if (!ellipsis || this->remaining_ <= 2) {
      this->buffer_.append(text.substr(0, static_cast<std::size_t>(this->remaining_)));
      this->remaining_ = 0;
    } else {
      this->buffer_.append(text.substr(0, static_cast<std::size_t>(this->remaining_ - 2)));
      this->buffer_.append("..");
      this->remaining_ = 0;
    }
    if (bold) {
      TerminalPalette::appendNormalWeight(this->buffer_, this->color_mode_);
    }
  }

  void appendGlyph(const std::string_view utf8_glyph, const int cols, const RgbColor& color, const bool bold = false) {
    if (this->remaining_ < cols) {
      return;
    }
    if (bold) {
      TerminalPalette::appendBold(this->buffer_, this->color_mode_);
    }
    TerminalPalette::appendFg(this->buffer_, color, this->color_mode_);
    this->buffer_.append(utf8_glyph);
    if (bold) {
      TerminalPalette::appendNormalWeight(this->buffer_, this->color_mode_);
    }
    this->remaining_ -= cols;
  }

  void appendSep(const int pad) {
    this->appendSpaces(pad);
    this->appendGlyph("│", 1, TerminalPalette::kDividerFg);
    this->appendSpaces(pad);
  }

  void appendKeyLabel(const std::string_view key, const int label_cols) {
    this->appendSpaces(1);
    this->appendText(key, TerminalPalette::kMutedFg, false, false);
    this->appendSpaces(std::max(1, label_cols - static_cast<int>(key.size())));
  }

  void appendBadge(const std::string_view glyph, const std::string_view label, const RgbColor& fg, const RgbColor& bg) {
    const int needed = 4 + static_cast<int>(label.size());
    if (this->remaining_ < needed) {
      this->appendText(label, fg, true);
      return;
    }
    TerminalPalette::appendBg(this->buffer_, bg, this->color_mode_);
    TerminalPalette::appendBold(this->buffer_, this->color_mode_);
    TerminalPalette::appendFg(this->buffer_, fg, this->color_mode_);
    this->buffer_.push_back(' ');
    this->buffer_.append(glyph);
    this->buffer_.push_back(' ');
    this->buffer_.append(label);
    this->buffer_.push_back(' ');
    TerminalPalette::appendRestoreCanvas(this->buffer_, this->color_mode_);
    this->remaining_ -= needed;
  }

  void appendMeter(const int bar_w, const double fraction, const RgbColor& start, const RgbColor& mid,
                   const RgbColor& end) {
    const int w = std::min(bar_w, this->remaining_);
    if (w <= 0) {
      return;
    }
    const int filled =
        std::clamp(static_cast<int>(std::lround(std::clamp(fraction, 0.0, 1.0) * static_cast<double>(w))), 0, w);
    RgbColor last_color{};
    for (int i = 0; i < filled; i++) {
      const double t = (w > 1) ? (static_cast<double>(i) / static_cast<double>(w - 1)) : 1.0;
      const RgbColor c = TerminalPalette::interpolate3Stop(t, start, mid, end);
      if (i == 0 || c != last_color) {
        TerminalPalette::appendFg(this->buffer_, c, this->color_mode_);
        last_color = c;
      }
      this->buffer_.append("■");
    }
    if (filled < w) {
      TerminalPalette::appendFg(this->buffer_, TerminalPalette::kGridFg, this->color_mode_);
      for (int i = filled; i < w; i++) {
        this->buffer_.append("▪");
      }
    }
    TerminalPalette::appendFg(this->buffer_, TerminalPalette::kInkFg, this->color_mode_);
    this->remaining_ -= w;
  }

  void appendDividerRule(const int count, const RgbColor& color = TerminalPalette::kDividerFg) {
    const int n = std::min(count, this->remaining_);
    if (n <= 0) {
      return;
    }
    TerminalPalette::appendFg(this->buffer_, color, this->color_mode_);
    for (int i = 0; i < n; i++) {
      this->buffer_.append("─");
    }
    this->remaining_ -= n;
  }

  void padToEnd() {
    if (this->remaining_ > 0) {
      this->buffer_.append(static_cast<std::size_t>(this->remaining_), ' ');
      this->remaining_ = 0;
    }
  }
};

struct TerminalBox {
  static void appendRepeat(std::string& buffer, const std::string_view token, const int count) {
    for (int i = 0; i < count; i++) {
      buffer.append(token);
    }
  }

  [[nodiscard]] static std::string truncateRightAscii(const std::string_view text, const int max_width) {
    if (max_width <= 0) {
      return {};
    }
    if (std::cmp_less_equal(text.size(), max_width)) {
      return std::string{text};
    }
    if (max_width <= 2) {
      return std::string{text.substr(0, static_cast<std::size_t>(max_width))};
    }
    return std::string{text.substr(0, static_cast<std::size_t>(max_width - 2))} + "..";
  }

  static void appendSideEdge(std::string& buffer, const RgbColor& border_color, const ColorModeEnum mode) {
    TerminalPalette::appendFg(buffer, border_color, mode);
    buffer.append("│");
    TerminalPalette::appendFg(buffer, TerminalPalette::kInkFg, mode);
  }

  struct Row : TerminalLine {
    RgbColor border_color_;
    bool right_pad_;

    Row(std::string& buffer, const int outer_w, const RgbColor& border_color, const ColorModeEnum mode,
        const bool right_pad = false)
        : TerminalLine(buffer, mode, outer_w - 2 - (right_pad ? 1 : 0)),
          border_color_(border_color),
          right_pad_(right_pad) {
      TerminalBox::appendSideEdge(this->buffer_, this->border_color_, this->color_mode_);
    }

    Row(const Row&) = delete;
    Row& operator=(const Row&) = delete;
    Row(Row&&) = delete;
    Row& operator=(Row&&) = delete;

    ~Row() {
      this->padToEnd();
      if (this->right_pad_) {
        this->buffer_.push_back(' ');
      }
      TerminalBox::appendSideEdge(this->buffer_, this->border_color_, this->color_mode_);
    }
  };

  static void appendRightPill(std::string& buffer, int& rem, const RgbColor& border_color, const ColorModeEnum mode,
                              const std::string_view open_corner, const std::string_view close_corner,
                              const std::string_view text) {
    if (text.empty() || rem < 7) {
      return;
    }
    const std::string fitted = TerminalBox::truncateRightAscii(text, rem - 4);
    TerminalBox::appendRepeat(buffer, "─", rem - static_cast<int>(fitted.size()) - 3);
    buffer.append(open_corner);
    TerminalPalette::appendFg(buffer, TerminalPalette::kMutedFg, mode);
    buffer.append(fitted);
    TerminalPalette::appendFg(buffer, border_color, mode);
    buffer.append(close_corner);
    buffer.append("─");
    rem = 0;
  }

  static void appendTopBorder(std::string& buffer, const int outer_w, const RgbColor& border_color,
                              const ColorModeEnum mode, const std::string_view sup_tag, const std::string_view title,
                              const std::string_view secondary_pill = {}, const std::string_view right_pill = {}) {
    TerminalPalette::appendFg(buffer, border_color, mode);
    buffer.append("╭");
    int rem = outer_w - 2;
    const int sup_cols = sup_tag.empty() ? 0 : 1;

    if (!title.empty() && rem >= 5 + sup_cols) {
      buffer.append("─┐");
      rem -= 2;
      if (sup_cols > 0) {
        TerminalPalette::appendBold(buffer, mode);
        TerminalPalette::appendFg(buffer, TerminalPalette::kHighlightFg, mode);
        buffer.append(sup_tag);
        rem -= sup_cols;
      }
      const std::string fitted = TerminalBox::truncateRightAscii(title, rem - 2);
      TerminalPalette::appendBold(buffer, mode);
      TerminalPalette::appendFg(buffer, TerminalPalette::kTitleFg, mode);
      buffer.append(fitted);
      TerminalPalette::appendNormalWeight(buffer, mode);
      TerminalPalette::appendFg(buffer, border_color, mode);
      buffer.append("┌");
      rem -= static_cast<int>(fitted.size()) + 1;
    }

    if (!secondary_pill.empty() && rem >= 8) {
      const int reserved_right = right_pill.empty() ? 1 : std::min<int>(static_cast<int>(right_pill.size()) + 4, 24);
      const int max_sec = std::min<int>(static_cast<int>(secondary_pill.size()), rem - reserved_right - 3);
      if (max_sec >= 4) {
        const std::string fitted = TerminalBox::truncateRightAscii(secondary_pill, max_sec);
        buffer.append("─┐");
        TerminalPalette::appendBold(buffer, mode);
        TerminalPalette::appendFg(buffer, TerminalPalette::kHighlightFg, mode);
        buffer.append(fitted);
        TerminalPalette::appendNormalWeight(buffer, mode);
        TerminalPalette::appendFg(buffer, border_color, mode);
        buffer.append("┌");
        rem -= static_cast<int>(fitted.size()) + 3;
      }
    }

    TerminalBox::appendRightPill(buffer, rem, border_color, mode, "┐", "┌", right_pill);
    TerminalBox::appendRepeat(buffer, "─", rem);
    buffer.append("╮");
    TerminalPalette::appendFg(buffer, TerminalPalette::kInkFg, mode);
  }

  static void appendTopBorderWithLegend(std::string& buffer, const int outer_w, const RgbColor& border_color,
                                        const ColorModeEnum mode, const std::string_view sup_tag,
                                        const std::string_view title, const std::span<const std::string_view> names,
                                        const std::span<const RgbColor> colors, const std::string_view fallback_right) {
    int legend_cols = 0;
    for (std::size_t i = 0; i < names.size(); i++) {
      legend_cols += (i > 0U ? 2 : 0) + 2 + static_cast<int>(names[i].size());
    }
    const int title_used = 3 + (sup_tag.empty() ? 0 : 1) + static_cast<int>(title.size());
    if (outer_w - 2 - title_used < legend_cols + 4) {
      TerminalBox::appendTopBorder(buffer, outer_w, border_color, mode, sup_tag, title, {}, fallback_right);
      return;
    }

    TerminalPalette::appendFg(buffer, border_color, mode);
    buffer.append("╭─┐");
    if (!sup_tag.empty()) {
      TerminalPalette::appendBold(buffer, mode);
      TerminalPalette::appendFg(buffer, TerminalPalette::kHighlightFg, mode);
      buffer.append(sup_tag);
    }
    TerminalPalette::appendBold(buffer, mode);
    TerminalPalette::appendFg(buffer, TerminalPalette::kTitleFg, mode);
    buffer.append(title);
    TerminalPalette::appendNormalWeight(buffer, mode);
    TerminalPalette::appendFg(buffer, border_color, mode);
    buffer.append("┌");

    const int rem = outer_w - 2 - (3 + (sup_tag.empty() ? 0 : 1) + static_cast<int>(title.size()));
    TerminalBox::appendRepeat(buffer, "─", rem - legend_cols - 3);
    buffer.append("┐");
    for (std::size_t i = 0; i < names.size(); i++) {
      if (i > 0U) {
        buffer.append("  ");
      }
      TerminalPalette::appendFg(buffer, colors[i], mode);
      buffer.append("■");
      buffer.push_back(' ');
      TerminalPalette::appendFg(buffer, TerminalPalette::kInkFg, mode);
      buffer.append(names[i]);
    }
    TerminalPalette::appendFg(buffer, border_color, mode);
    buffer.append("┌─╮");
    TerminalPalette::appendFg(buffer, TerminalPalette::kInkFg, mode);
  }

  static void appendBottomBorder(std::string& buffer, const int outer_w, const RgbColor& border_color,
                                 const ColorModeEnum mode, const std::string_view left_pill = {},
                                 const std::string_view right_pill = {}) {
    TerminalPalette::appendFg(buffer, border_color, mode);
    buffer.append("╰");
    int rem = outer_w - 2;

    if (!left_pill.empty() && rem >= 7) {
      const int right_reserve =
          right_pill.empty() ? 1 : std::min<int>(static_cast<int>(right_pill.size()) + 4, rem / 2);
      const int max_left = std::min<int>(static_cast<int>(left_pill.size()), rem - right_reserve - 3);
      if (max_left >= 3) {
        const std::string fitted = TerminalBox::truncateRightAscii(left_pill, max_left);
        buffer.append("─┘");
        TerminalPalette::appendFg(buffer, TerminalPalette::kMutedFg, mode);
        buffer.append(fitted);
        TerminalPalette::appendFg(buffer, border_color, mode);
        buffer.append("└");
        rem -= static_cast<int>(fitted.size()) + 3;
      }
    }

    TerminalBox::appendRightPill(buffer, rem, border_color, mode, "┘", "└", right_pill);
    TerminalBox::appendRepeat(buffer, "─", rem);
    buffer.append("╯");
    TerminalPalette::appendFg(buffer, TerminalPalette::kInkFg, mode);
  }
};

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_TERMINAL_CANVAS_CPP_
