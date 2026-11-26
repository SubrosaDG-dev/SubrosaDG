/**
 * @file CommandLine.cpp
 * @brief The header file of SubrosaDG command line output.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-12-06
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_COMMAND_LINE_CPP_
#define SUBROSA_DG_COMMAND_LINE_CPP_

#include <gmsh.h>

#include <Eigen/Core>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <magic_enum/magic_enum.hpp>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <sycl/sycl.hpp>
#include <system_error>
#include <type_traits>
#include <vector>

#include "Cmake.cpp"
#include "Solver/TimeIntegration.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Concept.cpp"
#include "Utils/Constant.cpp"
#include "Utils/Enum.cpp"
#include "View/TerminalCanvas.cpp"

namespace SubrosaDG {

template <typename SimulationControl>
[[nodiscard]] constexpr std::string_view getConservedVariableName(const int index) {
  constexpr std::array<std::string_view, 4> kNames{"rho", "rho*u", "rho*v", "rho*w"};
  if (index <= SimulationControl::kDimension) {
    return kNames[static_cast<Usize>(index)];
  }
  if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
    return "rho*E";
  } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
    return "rho*e";
  }
}

template <typename SimulationControl>
[[nodiscard]] constexpr RgbColor getConservedVariableRgb(const int index) {
  if (index == 0) {
    return TerminalPalette::kVarRho;
  }
  if (index == 1) {
    return TerminalPalette::kVarRhoU;
  }
  if (index == 2 && index <= SimulationControl::kDimension) {
    return TerminalPalette::kVarRhoV;
  }
  if (index == 3 && index <= SimulationControl::kDimension) {
    return TerminalPalette::kVarRhoW;
  }
  return TerminalPalette::kVarEnergy;
}

template <typename SimulationControl>
[[nodiscard]] constexpr std::string_view getEquationModelShortName() {
  if constexpr (SimulationControl::kEquationModel == EquationModelEnum::CompressibleEuler) {
    return "CEuler";
  } else if constexpr (SimulationControl::kEquationModel == EquationModelEnum::CompressibleNS) {
    return "CNS";
  } else if constexpr (SimulationControl::kEquationModel == EquationModelEnum::IncompressibleEuler) {
    return "IncEuler";
  } else if constexpr (SimulationControl::kEquationModel == EquationModelEnum::IncompressibleNS) {
    return "IncNS";
  } else if constexpr (SimulationControl::kEquationModel == EquationModelEnum::CompressibleRANS) {
    return "CRANS";
  } else {
    return magic_enum::enum_name(SimulationControl::kEquationModel);
  }
}

template <typename SimulationControl>
[[nodiscard]] constexpr std::string_view getConvectiveFluxShortName() {
  if constexpr (SimulationControl::kConvectiveFlux == ConvectiveFluxEnum::LaxFriedrichs) {
    return "LF";
  } else if constexpr (SimulationControl::kConvectiveFlux == ConvectiveFluxEnum::HLLC) {
    return "HLLC";
  } else if constexpr (SimulationControl::kConvectiveFlux == ConvectiveFluxEnum::Roe) {
    return "Roe";
  } else if constexpr (SimulationControl::kConvectiveFlux == ConvectiveFluxEnum::Central) {
    return "Central";
  } else if constexpr (SimulationControl::kConvectiveFlux == ConvectiveFluxEnum::Exact) {
    return "Exact";
  } else {
    return magic_enum::enum_name(SimulationControl::kConvectiveFlux);
  }
}

template <typename SimulationControl>
[[nodiscard]] constexpr std::string_view getViscousFluxShortName() {
  if constexpr (IsNS<SimulationControl::kEquationModel> ||
                SimulationControl::kEquationModel == EquationModelEnum::CompressibleRANS) {
    if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
      return "BR1";
    } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
      return "BR2";
    }
  }
  return {};
}

template <typename SimulationControl>
[[nodiscard]] constexpr std::string_view getTimeIntegrationShortName() {
  if constexpr (SimulationControl::kTimeIntegration == TimeIntegrationEnum::ForwardEuler) {
    return "FE";
  } else if constexpr (SimulationControl::kTimeIntegration == TimeIntegrationEnum::HeunRK2) {
    return "RK2";
  } else if constexpr (SimulationControl::kTimeIntegration == TimeIntegrationEnum::SSPRK3) {
    return "SSPRK3";
  } else {
    return magic_enum::enum_name(SimulationControl::kTimeIntegration);
  }
}

[[nodiscard]] inline std::string_view formatNonfiniteValue(const Real value) {
  if (std::isnan(value)) {
    return "nan";
  }
  return (value > 0.0_r) ? "inf" : "-inf";
}

namespace TuiFormat {

inline constexpr std::array<std::string_view, 6> kSupTags{"¹", "²", "³", "⁴", "⁵", "⁶"};

[[nodiscard]] inline std::string buildVersionLabel() {
  std::string_view short_version = kSubrosaDGVersionString;
  const std::size_t separator = short_version.find(" - ");
  if (separator != std::string_view::npos) {
    short_version = short_version.substr(0, separator);
  }
  if (!kSubrosaDGBuildType.empty()) {
    return std::format("{} ({})", short_version, kSubrosaDGBuildType);
  }
  return std::string{short_version};
}

[[nodiscard]] inline std::string buildDeviceName() {
  const std::string raw = kDevice.get_info<sycl::info::device::name>();
  std::string compact;
  compact.reserve(raw.size());
  bool previous_space = true;
  for (const char ch : raw) {
    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
      if (!previous_space) {
        compact.push_back(' ');
        previous_space = true;
      }
    } else {
      compact.push_back(ch);
      previous_space = false;
    }
  }
  if (!compact.empty() && compact.back() == ' ') {
    compact.pop_back();
  }
  return compact;
}

[[nodiscard]] inline std::string shortenPath(const std::filesystem::path& path) {
  if (path.empty()) {
    return "-";
  }
  std::error_code error_code;
  const std::filesystem::path relative = std::filesystem::relative(path, kProjectSourceDirectory, error_code);
  if (!error_code && !relative.empty()) {
    const std::string relative_str = relative.string();
    if (!relative_str.starts_with("..")) {
      return relative_str;
    }
  }
  return path.string();
}

[[nodiscard]] inline std::string extractDirectoryName(const std::filesystem::path& directory) {
  if (directory.empty()) {
    return {};
  }
  std::filesystem::path leaf = directory.filename();
  if (leaf.empty()) {
    leaf = directory.parent_path().filename();
  }
  return leaf.string();
}

[[nodiscard]] inline std::string formatDuration(const double seconds) {
  if (!std::isfinite(seconds) || seconds < 0.0) {
    return "--:--:--";
  }
  const std::int64_t total_seconds = static_cast<std::int64_t>(std::floor(seconds + 0.5));
  return std::format("{:02d}:{:02d}:{:02d}", total_seconds / 3600, (total_seconds % 3600) / 60, total_seconds % 60);
}

[[nodiscard]] inline std::string formatCompactRate(const double rate) {
  if (!std::isfinite(rate) || rate <= 0.0) {
    return "0";
  }
  if (rate >= 100000.0) {
    return std::format("{:.0f}k", rate / 1000.0);
  }
  if (rate >= 10000.0) {
    return std::format("{:.1f}k", rate / 1000.0);
  }
  if (rate >= 100.0) {
    return std::format("{:.0f}", rate);
  }
  if (rate >= 10.0) {
    return std::format("{:.1f}", rate);
  }
  return std::format("{:.2f}", rate);
}

[[nodiscard]] inline std::string formatDecade(const int exponent) {
  return (exponent >= 0) ? std::format("1e+{}", exponent) : std::format("1e{}", exponent);
}

[[nodiscard]] inline double niceRateCeil(const double value) {
  if (!std::isfinite(value) || value <= 0.0) {
    return 10.0;
  }
  const double base = std::pow(10.0, std::floor(std::log10(value)));
  const double normalized = value / base;
  constexpr std::array<double, 11> kSteps{1.0, 1.2, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 8.0, 10.0};
  for (const double step : kSteps) {
    if (normalized <= step) {
      return step * base;
    }
  }
  return 10.0 * base;
}

[[nodiscard]] inline std::optional<double> computeDecadeDrop(const Real peak, const Real value) {
  if (peak > 0.0_r && value > 0.0_r && std::isfinite(value)) {
    return std::max(0.0, std::log10(static_cast<double>(peak) / static_cast<double>(value)));
  }
  return std::nullopt;
}

}  // namespace TuiFormat

template <typename T, int Capacity>
struct RingBuffer {
  std::array<T, static_cast<std::size_t>(Capacity)> data_{};
  int head_{0};
  int count_{0};

  void clear() {
    this->head_ = 0;
    this->count_ = 0;
  }

  void push(const T& value) {
    const int write_index = (this->head_ + this->count_) % Capacity;
    if (this->count_ == Capacity) {
      this->head_ = (this->head_ + 1) % Capacity;
    } else {
      this->count_++;
    }
    this->data_[static_cast<std::size_t>(write_index)] = value;
  }

  [[nodiscard]] int size() const { return this->count_; }

  [[nodiscard]] bool empty() const { return this->count_ == 0; }

  [[nodiscard]] const T& operator[](const int index) const {
    return this->data_[static_cast<std::size_t>((this->head_ + index) % Capacity)];
  }

  [[nodiscard]] const T& front() const { return (*this)[0]; }

  [[nodiscard]] const T& back() const { return (*this)[this->count_ - 1]; }
};

template <int VariableNumber>
struct ResidualBucket {
  int step_begin_{0};
  int step_end_{0};
  Eigen::Vector<Real, VariableNumber> min_{Eigen::Vector<Real, VariableNumber>::Constant(kRealMax)};
  Eigen::Vector<Real, VariableNumber> max_{Eigen::Vector<Real, VariableNumber>::Zero()};
  Eigen::Vector<Real, VariableNumber> last_{Eigen::Vector<Real, VariableNumber>::Zero()};
};

template <int VariableNumber>
struct ResidualHistory {
  using Clock = std::chrono::steady_clock;

  static constexpr int kCapacity = 2048;
  static constexpr int kRecentCapacity = 20;
  static constexpr int kRateHistoryCapacity = 160;
  static constexpr double kTrendThreshold = 0.05;

  enum class TrendEnum : std::uint8_t {
    Decreasing,
    Stagnant,
    Increasing,
  };

  struct RecentSample {
    int step_{0};
    Clock::time_point timestamp_;
    Eigen::Vector<Real, VariableNumber> residual_{Eigen::Vector<Real, VariableNumber>::Zero()};
  };

  std::vector<ResidualBucket<VariableNumber>> buckets_;
  int samples_per_bucket_{1};
  int pending_count_{0};

  RingBuffer<RecentSample, kRecentCapacity> recent_;
  RingBuffer<double, kRateHistoryCapacity> rate_history_;
  Eigen::Vector<Real, VariableNumber> historical_max_{Eigen::Vector<Real, VariableNumber>::Zero()};

  Real global_min_residual_{kRealMax};
  int global_min_step_{-1};
  std::int64_t total_samples_{0};
  double rate_max_{0.0};
  double rate_min_{kRealMax};

  ResidualHistory() { this->buckets_.reserve(static_cast<std::size_t>(kCapacity)); }

  void clear() {
    this->buckets_.clear();
    this->samples_per_bucket_ = 1;
    this->pending_count_ = 0;
    this->recent_.clear();
    this->rate_history_.clear();
    this->historical_max_.setZero();
    this->global_min_residual_ = kRealMax;
    this->global_min_step_ = -1;
    this->total_samples_ = 0;
    this->rate_max_ = 0.0;
    this->rate_min_ = kRealMax;
  }

  void compactBuckets() {
    const std::size_t merged_count = this->buckets_.size() / 2U;
    for (std::size_t i = 0; i < merged_count; i++) {
      const ResidualBucket<VariableNumber>& lhs = this->buckets_[2U * i];
      const ResidualBucket<VariableNumber>& rhs = this->buckets_[2U * i + 1U];
      ResidualBucket<VariableNumber> merged = lhs;
      merged.step_end_ = rhs.step_end_;
      merged.last_ = rhs.last_;
      for (int v = 0; v < VariableNumber; v++) {
        if (rhs.max_(v) > 0.0_r) {
          merged.min_(v) = std::min(merged.min_(v), rhs.min_(v));
          merged.max_(v) = std::max(merged.max_(v), rhs.max_(v));
        }
      }
      this->buckets_[i] = merged;
    }
    this->buckets_.resize(merged_count);
    this->samples_per_bucket_ *= 2;
  }

  void push(const int step, const Eigen::Vector<Real, VariableNumber>& residual, const Clock::time_point timestamp) {
    this->total_samples_++;
    for (int v = 0; v < VariableNumber; v++) {
      if (residual(v) > 0.0_r && std::isfinite(residual(v))) {
        this->historical_max_(v) = std::max(this->historical_max_(v), residual(v));
        if (residual(v) < this->global_min_residual_) {
          this->global_min_residual_ = residual(v);
          this->global_min_step_ = step;
        }
      }
    }

    this->recent_.push(RecentSample{step, timestamp, residual});

    if (this->recent_.size() >= 2) {
      const int lookback = std::min(this->recent_.size() - 1, 4);
      const RecentSample& older = this->recent_[this->recent_.size() - 1 - lookback];
      const double elapsed_s = std::chrono::duration<double>(timestamp - older.timestamp_).count();
      const int delta_step = step - older.step_;
      if (elapsed_s > 1.0e-9 && delta_step > 0) {
        const double local_rate = static_cast<double>(delta_step) / elapsed_s;
        if (std::isfinite(local_rate) && local_rate > 0.0) {
          this->rate_history_.push(local_rate);
          this->rate_max_ = std::max(this->rate_max_, local_rate);
          this->rate_min_ = std::min(this->rate_min_, local_rate);
        }
      }
    }

    if (this->buckets_.empty() || this->pending_count_ == this->samples_per_bucket_) {
      if (static_cast<int>(this->buckets_.size()) == kCapacity) {
        this->compactBuckets();
      }
      ResidualBucket<VariableNumber> fresh{};
      fresh.step_begin_ = step;
      this->buckets_.push_back(fresh);
      this->pending_count_ = 0;
    }

    ResidualBucket<VariableNumber>& bucket = this->buckets_.back();
    bucket.step_end_ = step;
    bucket.last_ = residual;
    for (int v = 0; v < VariableNumber; v++) {
      if (residual(v) > 0.0_r && std::isfinite(residual(v))) {
        bucket.min_(v) = std::min(bucket.min_(v), residual(v));
        bucket.max_(v) = std::max(bucket.max_(v), residual(v));
      }
    }
    this->pending_count_++;
  }

  [[nodiscard]] double computeAverageThroughput(const int current_step, const int iteration_start,
                                                const double phase_elapsed_s) const {
    const int completed_steps = current_step - iteration_start;
    if (phase_elapsed_s > 1.0e-9 && completed_steps > 0) {
      return static_cast<double>(completed_steps) / phase_elapsed_s;
    }
    return 0.0;
  }

  [[nodiscard]] double computeThroughput(const int current_step, const int iteration_start,
                                         const double phase_elapsed_s) const {
    if (this->recent_.size() >= 2) {
      const RecentSample& first = this->recent_.front();
      const RecentSample& last = this->recent_.back();
      const double elapsed_s = std::chrono::duration<double>(last.timestamp_ - first.timestamp_).count();
      const int delta_step = last.step_ - first.step_;
      if (elapsed_s > 1.0e-9 && delta_step > 0) {
        return static_cast<double>(delta_step) / elapsed_s;
      }
    }
    return this->computeAverageThroughput(current_step, iteration_start, phase_elapsed_s);
  }

  [[nodiscard]] TrendEnum computeTrend(const int variable_index) const {
    int count = 0;
    double sum_x = 0.0;
    double sum_y = 0.0;
    for (int i = 0; i < this->recent_.size(); i++) {
      const RecentSample& sample = this->recent_[i];
      const Real value = sample.residual_(variable_index);
      if (value > 0.0_r && std::isfinite(value)) {
        sum_x += static_cast<double>(sample.step_);
        sum_y += std::log10(static_cast<double>(value));
        count++;
      }
    }
    if (count < 2) {
      return TrendEnum::Stagnant;
    }
    const double mean_x = sum_x / static_cast<double>(count);
    const double mean_y = sum_y / static_cast<double>(count);
    double s_xx = 0.0;
    double s_xy = 0.0;
    for (int i = 0; i < this->recent_.size(); i++) {
      const RecentSample& sample = this->recent_[i];
      const Real value = sample.residual_(variable_index);
      if (value > 0.0_r && std::isfinite(value)) {
        const double dx = static_cast<double>(sample.step_) - mean_x;
        const double dy = std::log10(static_cast<double>(value)) - mean_y;
        s_xx += dx * dx;
        s_xy += dx * dy;
      }
    }
    if (s_xx <= 0.0) {
      return TrendEnum::Stagnant;
    }
    // Regress log10(r) against actual iteration steps, scaled to decades per 1000 steps.
    const double slope_per_1000_steps = (s_xy / s_xx) * 1000.0;
    if (slope_per_1000_steps < -kTrendThreshold) {
      return TrendEnum::Decreasing;
    }
    if (slope_per_1000_steps > kTrendThreshold) {
      return TrendEnum::Increasing;
    }
    return TrendEnum::Stagnant;
  }
};

template <typename SimulationControl>
struct CommandLineTui {
  using Clock = std::chrono::steady_clock;
  using TrendEnum = ResidualHistory<SimulationControl::kConservedVariableNumber>::TrendEnum;

  static constexpr int kVariableNumber = SimulationControl::kConservedVariableNumber;
  static constexpr std::chrono::milliseconds kTuiRefreshInterval{100};
  static constexpr int kSidePanelMinWidth = 84;
  static constexpr int kLeftAxisWidth = 8;
  static constexpr int kMaxDecades = 16;

  enum class PhaseEnum : std::uint8_t {
    Mesh,
    Solver,
    SolverFinished,
    View,
    ViewFinished,
  };

  struct PhaseBadgeStyle {
    std::string_view glyph_;
    std::string_view label_;
    RgbColor fg_;
    RgbColor bg_;
    RgbColor accent_;
  };

  struct LayoutMetrics {
    int width_{80};
    int height_{24};
    int header_h_{3};
    int middle_h_{18};
    bool compact_mode_{false};
    bool show_side_panel_{false};
    bool show_throughput_{false};
    bool show_inline_legend_{false};
    bool tall_vars_{false};
    int left_outer_w_{80};
    int side_outer_w_{0};
    int residual_h_{18};
    int throughput_h_{0};
    int r1_h_{0};
    int r2_h_{0};
    int r3_h_{0};
    int vars_tag_{1};
    int stats_tag_{2};
    int pipeline_tag_{4};
    int progress_tag_{1};
  };

  // Precomputed once per frame so card row renderers stay purely declarative.
  struct FrameMetrics {
    PhaseBadgeStyle badge_;
    double solver_wall_s_{0.0};
    double view_wall_s_{0.0};
    double active_wall_s_{0.0};
    double cur_rate_{0.0};
    double avg_rate_{0.0};
    double view_rate_{0.0};
    double progress_fraction_{0.0};
    std::string eta_text_{"--:--:--"};
    int min_var_{-1};
    int max_var_{-1};
    std::array<TrendEnum, static_cast<std::size_t>(kVariableNumber)> trends_{};
    int dec_count_{0};
    int stag_count_{0};
    int inc_count_{0};
    int x_min_{0};
    int x_max_{10};
    int plot_w_{0};
    int plot_h_{0};
    bool can_plot_{false};
  };

  struct VerticalScale {
    int stride_{1};
    int tick_intervals_{1};
    int rows_per_tick_{1};
    double anchor_dot_y_{0.0};
    double dots_per_decade_{4.0};
  };

  ResidualHistory<kVariableNumber> history_;
  Real delta_time_{0.0_r};
  Real time_start_{0.0_r};
  Real cfl_{0.0_r};
  Clock::time_point phase_start_{Clock::now()};
  Clock::time_point last_render_;
  double mesh_elapsed_s_{0.0};
  double solver_elapsed_s_{0.0};
  double view_elapsed_s_{0.0};

  // Pre-allocated scratch buffers reused across frames to avoid steady-state heap allocations.
  std::vector<Real> col_min_;
  std::vector<Real> col_max_;
  std::vector<Real> col_last_;
  std::vector<std::uint8_t> col_has_data_;
  std::vector<std::uint8_t> col_has_bucket_;
  std::vector<int> y_tick_row_exponent_;
  std::vector<std::uint8_t> y_tick_row_has_label_;
  std::vector<std::uint8_t> x_axis_has_tick_;
  std::string version_label_;
  std::string device_name_;
  std::string case_name_;
  std::string scheme_label_;
  std::string frame_buffer_;
  std::string x_label_line_;
  std::filesystem::path solver_output_directory_;
  std::filesystem::path view_output_directory_;
  BrailleCanvas canvas_;
  BrailleCanvas speed_canvas_;

  Isize node_number_{0};
  Isize volume_element_number_{0};
  int iteration_start_{0};
  int iteration_end_{0};
  int current_step_{0};
  int error_output_interval_{1};
  int snapshot_total_{0};
  int snapshot_completed_{0};
  int y_lo_{-8};
  int y_hi_{0};
  double speed_y_max_{10.0};

  TerminalScreen screen_;
  ColorModeEnum color_mode_{TerminalScreen::detectColorMode()};
  bool has_rendered_{false};
  bool mesh_ready_{false};
  bool solver_started_{false};
  bool solver_completed_{false};
  bool solver_failed_{false};
  bool view_started_{false};
  bool view_completed_{false};
  bool summary_printed_{false};
  PhaseEnum phase_{PhaseEnum::Mesh};
  bool y_range_initialized_{false};

  CommandLineTui()
      : version_label_(TuiFormat::buildVersionLabel()),
        device_name_(TuiFormat::buildDeviceName()),
        scheme_label_(buildSchemeLabel()) {
    this->frame_buffer_.reserve(65536U);
  }

  CommandLineTui(const CommandLineTui&) = delete;
  CommandLineTui& operator=(const CommandLineTui&) = delete;
  CommandLineTui(CommandLineTui&&) = delete;
  CommandLineTui& operator=(CommandLineTui&&) = delete;

  [[nodiscard]] static std::string buildSchemeLabel() {
    const std::string_view eq = getEquationModelShortName<SimulationControl>();
    const std::string_view conv = getConvectiveFluxShortName<SimulationControl>();
    const std::string_view visc = getViscousFluxShortName<SimulationControl>();
    if (!visc.empty()) {
      return std::format("{}D P{} {} {}/{}", SimulationControl::kDimension, SimulationControl::kPolynomialOrder, eq,
                         conv, visc);
    }
    return std::format("{}D P{} {} {}", SimulationControl::kDimension, SimulationControl::kPolynomialOrder, eq, conv);
  }

  [[nodiscard]] static int niceCeil(const int value) {
    const std::int64_t target = std::max<std::int64_t>(value, 1);
    std::int64_t base = 1;
    while (base * 10 < target) {
      base *= 10;
    }
    if (target <= base) {
      return static_cast<int>(base);
    }
    if (target <= 2 * base) {
      return static_cast<int>(2 * base);
    }
    if (target <= 5 * base) {
      return static_cast<int>(5 * base);
    }
    return static_cast<int>(std::min<std::int64_t>(10 * base, std::numeric_limits<int>::max()));
  }

  static constexpr std::array<std::string_view, static_cast<std::size_t>(kVariableNumber)> getVariableNames() {
    std::array<std::string_view, static_cast<std::size_t>(kVariableNumber)> names{};
    for (int i = 0; i < kVariableNumber; i++) {
      names[static_cast<std::size_t>(i)] = getConservedVariableName<SimulationControl>(i);
    }
    return names;
  }

  static constexpr std::array<RgbColor, static_cast<std::size_t>(kVariableNumber)> getRgbPalette() {
    std::array<RgbColor, static_cast<std::size_t>(kVariableNumber)> palette{};
    for (int i = 0; i < kVariableNumber; i++) {
      palette[static_cast<std::size_t>(i)] = getConservedVariableRgb<SimulationControl>(i);
    }
    return palette;
  }

  [[nodiscard]] PhaseBadgeStyle getPhaseBadgeStyle() const {
    if (this->solver_failed_) {
      return PhaseBadgeStyle{"✗", "FAIL", TerminalPalette::kBadgeFailFg, TerminalPalette::kBadgeFailBg,
                             TerminalPalette::kBadFg};
    }
    switch (this->phase_) {
    case PhaseEnum::Mesh:
      return PhaseBadgeStyle{"●", "MESH", TerminalPalette::kBadgeMeshFg, TerminalPalette::kBadgeMeshBg,
                             TerminalPalette::kBoxHeader};
    case PhaseEnum::Solver:
      return PhaseBadgeStyle{"●", "SOLVE", TerminalPalette::kBadgeSolveFg, TerminalPalette::kBadgeSolveBg,
                             TerminalPalette::kBoxResidual};
    case PhaseEnum::SolverFinished:
      return PhaseBadgeStyle{"✓", "SOLVED", TerminalPalette::kBadgeDoneFg, TerminalPalette::kBadgeDoneBg,
                             TerminalPalette::kGoodFg};
    case PhaseEnum::View:
      return PhaseBadgeStyle{"●", "VIEW", TerminalPalette::kBadgeViewFg, TerminalPalette::kBadgeViewBg,
                             TerminalPalette::kWarnFg};
    case PhaseEnum::ViewFinished:
      return PhaseBadgeStyle{"✓", "DONE", TerminalPalette::kBadgeDoneFg, TerminalPalette::kBadgeDoneBg,
                             TerminalPalette::kGoodFg};
    }
  }

  [[nodiscard]] const std::filesystem::path& activeOutputDirectory() const {
    return (this->phase_ == PhaseEnum::View || this->phase_ == PhaseEnum::ViewFinished)
               ? this->view_output_directory_
               : this->solver_output_directory_;
  }

  void enterAlternateScreen() { this->screen_.enter(); }

  void leaveAlternateScreen() { this->screen_.leave(); }

  [[nodiscard]] bool isRenderDue(const Clock::time_point now) const {
    return !this->has_rendered_ || (now - this->last_render_ >= kTuiRefreshInterval);
  }

  void setMeshFile(const std::filesystem::path& mesh_file_path) { this->case_name_ = mesh_file_path.stem().string(); }

  void setMeshReady(const Isize node_number, const Isize volume_element_number, const double elapsed_s) {
    this->node_number_ = node_number;
    this->volume_element_number_ = volume_element_number;
    this->mesh_elapsed_s_ = elapsed_s;
    this->mesh_ready_ = true;
    this->phase_ = PhaseEnum::Mesh;
  }

  void initializeSolver(const int iteration_start, const int iteration_end, const Real delta_time,
                        const Real time_start, const int error_output_interval,
                        const std::filesystem::path& output_directory, const Clock::time_point phase_start,
                        const Real cfl = 0.0_r) {
    this->iteration_start_ = iteration_start;
    this->iteration_end_ = iteration_end;
    this->current_step_ = iteration_start;
    this->delta_time_ = delta_time;
    this->time_start_ = time_start;
    this->cfl_ = cfl;
    this->error_output_interval_ = std::max(error_output_interval, 1);
    this->solver_output_directory_ = output_directory;
    if (const std::string dir_name = TuiFormat::extractDirectoryName(output_directory); !dir_name.empty()) {
      this->case_name_ = dir_name;
    }
    this->phase_start_ = phase_start;
    this->solver_started_ = true;
    this->solver_completed_ = false;
    this->solver_failed_ = false;
    this->phase_ = PhaseEnum::Solver;
    this->history_.clear();
    this->y_range_initialized_ = false;
    this->y_lo_ = -8;
    this->y_hi_ = 0;
  }

  void recordSample(const int step, const Eigen::Vector<Real, kVariableNumber>& residual,
                    const Clock::time_point timestamp) {
    this->current_step_ = step;
    this->history_.push(step, residual, timestamp);
  }

  void finalizeSolver(const int step, const bool completed, const double elapsed_s) {
    this->current_step_ = step;
    this->solver_elapsed_s_ = elapsed_s;
    this->solver_completed_ = completed;
    this->solver_failed_ = !completed;
    this->phase_ = PhaseEnum::SolverFinished;
  }

  void initializeView(const int snapshot_total, const std::filesystem::path& output_directory,
                      const Clock::time_point phase_start) {
    this->snapshot_total_ = snapshot_total;
    this->snapshot_completed_ = 0;
    this->view_output_directory_ = output_directory;
    this->phase_start_ = phase_start;
    this->view_started_ = true;
    this->view_completed_ = false;
    this->phase_ = PhaseEnum::View;
  }

  void updateView(const int snapshot_completed) { this->snapshot_completed_ = snapshot_completed; }

  void finalizeView(const double elapsed_s) {
    this->view_elapsed_s_ = elapsed_s;
    this->view_completed_ = true;
    this->phase_ = PhaseEnum::ViewFinished;
  }

  void updateVerticalRange() {
    Real data_min = kRealMax;
    Real data_max = 0.0_r;
    for (const ResidualBucket<kVariableNumber>& bucket : this->history_.buckets_) {
      for (int v = 0; v < kVariableNumber; v++) {
        if (bucket.max_(v) > 0.0_r) {
          data_min = std::min(data_min, bucket.min_(v));
          data_max = std::max(data_max, bucket.max_(v));
        }
      }
    }
    if (data_max <= 0.0_r || !std::isfinite(data_min) || !std::isfinite(data_max)) {
      this->y_range_initialized_ = false;
      this->y_lo_ = -8;
      this->y_hi_ = 0;
      return;
    }

    int target_hi = static_cast<int>(std::ceil(std::log10(static_cast<double>(data_max))));
    int target_lo = static_cast<int>(std::floor(std::log10(static_cast<double>(data_min))));
    if (target_hi <= target_lo) {
      target_hi = target_lo + 1;
    }
    if (target_hi - target_lo > kMaxDecades) {
      target_lo = target_hi - kMaxDecades;
    }

    if (!this->y_range_initialized_) {
      this->y_lo_ = target_lo;
      this->y_hi_ = target_hi;
      this->y_range_initialized_ = true;
      return;
    }

    // Hysteresis: expand immediately on exceedance, shrink only after > 1 decade of contraction.
    if (target_hi > this->y_hi_ || target_hi < this->y_hi_ - 1) {
      this->y_hi_ = target_hi;
    }
    if (target_lo < this->y_lo_ || target_lo > this->y_lo_ + 1) {
      this->y_lo_ = target_lo;
    }
    if (this->y_hi_ <= this->y_lo_) {
      this->y_hi_ = this->y_lo_ + 1;
    }
    if (this->y_hi_ - this->y_lo_ > kMaxDecades) {
      this->y_lo_ = this->y_hi_ - kMaxDecades;
    }
  }

  [[nodiscard]] VerticalScale computeVerticalScale(const int plot_h) const {
    const int decades = std::max(1, this->y_hi_ - this->y_lo_);
    const int available_rows = std::max(1, plot_h - 1);
    const int max_intervals = std::max(1, available_rows / 2);

    int stride = 1;
    int tick_intervals = decades;
    constexpr std::array<int, 8> kStrides{1, 2, 3, 4, 5, 8, 10, 16};
    for (const int candidate : kStrides) {
      stride = candidate;
      tick_intervals = (decades + candidate - 1) / candidate;
      if (tick_intervals <= max_intervals) {
        break;
      }
    }
    const int rows_per_tick = std::max(1, available_rows / tick_intervals);
    // Anchor y_lo_ at the vertical center of the bottom character row so every tick lands on an
    // exact integer row spacing while keeping any indivisible remainder as blank top margin.
    const double anchor_dot_y = static_cast<double>(4 * (plot_h - 1)) + 1.5;
    const double dots_per_decade = static_cast<double>(4 * rows_per_tick) / static_cast<double>(stride);
    return VerticalScale{
        .stride_ = stride,
        .tick_intervals_ = tick_intervals,
        .rows_per_tick_ = rows_per_tick,
        .anchor_dot_y_ = anchor_dot_y,
        .dots_per_decade_ = dots_per_decade,
    };
  }

  [[nodiscard]] int mapLogToDotY(const double log10_value, const int dot_height, const VerticalScale& y_scale) const {
    const double dot_y =
        y_scale.anchor_dot_y_ - (log10_value - static_cast<double>(this->y_lo_)) * y_scale.dots_per_decade_;
    return std::clamp(static_cast<int>(std::lround(dot_y)), 0, dot_height - 1);
  }

  void computeHorizontalRange(int& x_min, int& x_max) const {
    x_min = this->iteration_start_;
    const int min_span = std::max(10, this->error_output_interval_);
    const int nice_span = CommandLineTui::niceCeil(std::max(this->current_step_ - x_min, min_span));
    if (this->iteration_end_ > x_min) {
      const std::int64_t expanded_end = static_cast<std::int64_t>(x_min) + static_cast<std::int64_t>(nice_span);
      x_max = static_cast<int>(std::min<std::int64_t>(this->iteration_end_, expanded_end));
    } else {
      x_max = x_min + nice_span;
    }
  }

  [[nodiscard]] static int mapStepToDotX(const int step, const int x_min, const double x_span, const int dot_w) {
    const double pos = (static_cast<double>(step - x_min) / x_span) * static_cast<double>(dot_w);
    return std::clamp(static_cast<int>(std::floor(pos)), 0, dot_w - 1);
  }

  void rasterizeCurves(const int plot_w, const int plot_h, const int x_min, const int x_max,
                       const VerticalScale& y_scale) {
    this->canvas_.resizeAndClear(plot_w, plot_h);
    if (this->history_.buckets_.empty()) {
      return;
    }

    const int dot_w = this->canvas_.dotWidth();
    const int dot_h = this->canvas_.dotHeight();
    const std::size_t dot_w_size = static_cast<std::size_t>(dot_w);
    if (this->col_min_.size() != dot_w_size) {
      this->col_min_.resize(dot_w_size);
      this->col_max_.resize(dot_w_size);
      this->col_last_.resize(dot_w_size);
      this->col_has_data_.resize(dot_w_size);
      this->col_has_bucket_.resize(dot_w_size);
    }

    const double x_span = static_cast<double>(x_max - x_min);

    for (int v = 0; v < kVariableNumber; v++) {
      std::ranges::fill(this->col_min_, kRealMax);
      std::ranges::fill(this->col_max_, 0.0_r);
      std::ranges::fill(this->col_last_, 0.0_r);
      std::ranges::fill(this->col_has_data_, std::uint8_t{0});
      std::ranges::fill(this->col_has_bucket_, std::uint8_t{0});

      int max_reached_col = -1;
      for (const ResidualBucket<kVariableNumber>& bucket : this->history_.buckets_) {
        if (bucket.step_end_ < x_min || bucket.step_begin_ > x_max) {
          continue;
        }
        const int col_begin = CommandLineTui::mapStepToDotX(bucket.step_begin_, x_min, x_span, dot_w);
        const int col_end = CommandLineTui::mapStepToDotX(bucket.step_end_, x_min, x_span, dot_w);
        max_reached_col = std::max(max_reached_col, col_end);
        const bool bucket_has_positive = bucket.max_(v) > 0.0_r;
        const bool last_valid = bucket.last_(v) > 0.0_r && std::isfinite(bucket.last_(v));
        for (int c = col_begin; c <= col_end; c++) {
          const std::size_t idx = static_cast<std::size_t>(c);
          this->col_has_bucket_[idx] = 1U;
          this->col_last_[idx] = last_valid ? bucket.last_(v) : 0.0_r;
          if (bucket_has_positive) {
            this->col_min_[idx] = std::min(this->col_min_[idx], bucket.min_(v));
            this->col_max_[idx] = std::max(this->col_max_[idx], bucket.max_(v));
            this->col_has_data_[idx] = 1U;
          }
        }
      }

      if (max_reached_col < 0) {
        continue;
      }

      const std::int8_t color_index = static_cast<std::int8_t>(v);
      bool have_prev = false;
      int prev_y_top = 0;
      int prev_y_bot = 0;
      Real last_valid_value = 0.0_r;

      for (int c = 0; c <= max_reached_col; c++) {
        const std::size_t idx = static_cast<std::size_t>(c);
        if (this->col_has_data_[idx] != 0U) {
          const int y_top = this->mapLogToDotY(std::log10(static_cast<double>(this->col_max_[idx])), dot_h, y_scale);
          const int y_bot = this->mapLogToDotY(std::log10(static_cast<double>(this->col_min_[idx])), dot_h, y_scale);
          int draw_top = y_top;
          int draw_bot = y_bot;
          if (have_prev) {
            if (prev_y_bot + 1 < y_top) {
              draw_top = prev_y_bot + 1;
            } else if (prev_y_top - 1 > y_bot) {
              draw_bot = prev_y_top - 1;
            }
          }
          this->canvas_.drawVerticalSegment(c, draw_top, draw_bot, color_index);
          prev_y_top = y_top;
          prev_y_bot = y_bot;
          have_prev = true;
          last_valid_value = this->col_last_[idx];
        } else if (this->col_has_bucket_[idx] != 0U) {
          // A bucket landed here with no positive finite sample; break curve continuity.
          have_prev = false;
          last_valid_value = 0.0_r;
        } else if (last_valid_value > 0.0_r) {
          // Sparse early run: hold predecessor bucket's last valid value across empty columns.
          const int y = this->mapLogToDotY(std::log10(static_cast<double>(last_valid_value)), dot_h, y_scale);
          this->canvas_.setDot(c, y, color_index);
          prev_y_top = y;
          prev_y_bot = y;
          have_prev = true;
        }
      }
    }
  }

  void rasterizeThroughput(const int plot_w, const int plot_h) {
    this->speed_canvas_.resizeAndClear(plot_w, plot_h);
    const int n = this->history_.rate_history_.size();
    if (n == 0) {
      this->speed_y_max_ = 10.0;
      return;
    }

    double visible_max = 0.0;
    for (int i = 0; i < n; i++) {
      visible_max = std::max(visible_max, this->history_.rate_history_[i]);
    }
    this->speed_y_max_ = TuiFormat::niceRateCeil(visible_max * 1.06);

    const int dot_w = this->speed_canvas_.dotWidth();
    const int dot_h = this->speed_canvas_.dotHeight();
    for (int c = 0; c < dot_w; c++) {
      double sample_rate = this->history_.rate_history_[0];
      if (n > 1) {
        const double pos = static_cast<double>(c) * static_cast<double>(n - 1) / static_cast<double>(dot_w - 1);
        const int i0 = static_cast<int>(std::floor(pos));
        const int i1 = std::min(i0 + 1, n - 1);
        const double frac = pos - static_cast<double>(i0);
        sample_rate = this->history_.rate_history_[i0] * (1.0 - frac) + this->history_.rate_history_[i1] * frac;
      }
      const double norm = std::clamp(sample_rate / this->speed_y_max_, 0.0, 1.0);
      const int y_top = static_cast<int>(std::lround((1.0 - norm) * static_cast<double>(dot_h - 1)));
      this->speed_canvas_.drawFilledToBottom(c, y_top, 0);
    }
  }

  void prepareVerticalTicks(const int plot_h, const VerticalScale& y_scale) {
    const std::size_t row_count = static_cast<std::size_t>(plot_h);
    this->y_tick_row_exponent_.assign(row_count, 0);
    this->y_tick_row_has_label_.assign(row_count, std::uint8_t{0});

    for (int i = 0; i <= y_scale.tick_intervals_; i++) {
      const int row = (plot_h - 1) - i * y_scale.rows_per_tick_;
      if (row < 0) {
        break;
      }
      const std::size_t idx = static_cast<std::size_t>(row);
      this->y_tick_row_exponent_[idx] = this->y_lo_ + i * y_scale.stride_;
      this->y_tick_row_has_label_[idx] = 1U;
    }
  }

  void prepareHorizontalTicks(const int left_inner_w, const int plot_w, const int x_min, const int x_max) {
    this->x_axis_has_tick_.assign(static_cast<std::size_t>(plot_w), std::uint8_t{0});
    this->x_label_line_.assign(static_cast<std::size_t>(left_inner_w), ' ');

    const int span = x_max - x_min;
    const int target_intervals = std::clamp(plot_w / 12, 1, 6);
    const int raw_step =
        std::max(1, static_cast<int>(std::ceil(static_cast<double>(span) / static_cast<double>(target_intervals))));
    const int tick_step = CommandLineTui::niceCeil(raw_step);

    int last_label_end = -1;
    for (std::int64_t val = x_min; val <= x_max; val += tick_step) {
      const double frac = static_cast<double>(val - x_min) / static_cast<double>(span);
      const int col = static_cast<int>(std::lround(frac * static_cast<double>(plot_w - 1)));
      const std::string label = std::to_string(val);
      const int label_len = static_cast<int>(label.size());
      int start = std::max(kLeftAxisWidth + col - label_len / 2, kLeftAxisWidth - 1);
      if (start + label_len > left_inner_w - 1) {
        start = left_inner_w - 1 - label_len;
      }
      if (start < 0 || (last_label_end >= 0 && start < last_label_end + 2)) {
        continue;
      }
      this->x_axis_has_tick_[static_cast<std::size_t>(col)] = 1U;
      for (int i = 0; i < label_len; i++) {
        this->x_label_line_[static_cast<std::size_t>(start + i)] = label[static_cast<std::size_t>(i)];
      }
      last_label_end = start + label_len;
    }
  }

  [[nodiscard]] LayoutMetrics computeLayout(const int width, const int height) const {
    LayoutMetrics m{};
    m.width_ = width;
    m.height_ = height;

    if (height < 10) {
      m.compact_mode_ = true;
      return m;
    }

    m.header_h_ = (height >= 32 && width >= 90) ? 4 : 3;
    m.middle_h_ = height - m.header_h_ - 3;
    m.show_side_panel_ = width >= kSidePanelMinWidth;

    if (m.show_side_panel_) {
      if (width >= 116) {
        m.side_outer_w_ = std::clamp(width / 3, 40, 44);
      } else if (width >= 112) {
        m.side_outer_w_ = 38;
      } else if (width >= 96) {
        m.side_outer_w_ = 32;
      } else {
        m.side_outer_w_ = 28;
      }
      m.left_outer_w_ = width - m.side_outer_w_;
    } else {
      m.left_outer_w_ = width;
    }

    // Enable the secondary live throughput Braille area graph on tall terminals (e.g. 120x40).
    m.show_throughput_ = (m.middle_h_ >= 24 && m.left_outer_w_ >= 40);
    m.throughput_h_ = m.show_throughput_ ? std::clamp((m.middle_h_ + 3) / 4, 7, 9) : 0;
    m.residual_h_ = m.middle_h_ - m.throughput_h_;
    m.show_inline_legend_ = (!m.show_side_panel_ && m.residual_h_ >= 8 && m.left_outer_w_ >= 34);

    int next_tag = m.show_throughput_ ? 2 : 1;
    if (m.show_side_panel_) {
      const int tall_r1_need = 2 * kVariableNumber + 2;
      const int compact_r1_need = kVariableNumber + 2;
      m.vars_tag_ = next_tag++;
      if (m.middle_h_ >= tall_r1_need + 18 && m.side_outer_w_ >= 34) {
        m.tall_vars_ = true;
        m.r1_h_ = tall_r1_need;
        m.r2_h_ = 10;
        m.r3_h_ = m.middle_h_ - m.r1_h_ - m.r2_h_;
        m.stats_tag_ = next_tag++;
        m.pipeline_tag_ = next_tag++;
      } else if (m.middle_h_ >= compact_r1_need + 7) {
        m.r1_h_ = compact_r1_need + ((m.middle_h_ >= compact_r1_need + 11) ? 1 : 0);
        m.r2_h_ = m.middle_h_ - m.r1_h_;
        m.stats_tag_ = next_tag++;
      } else {
        m.r1_h_ = m.middle_h_;
      }
    }
    m.progress_tag_ = next_tag;
    return m;
  }

  [[nodiscard]] FrameMetrics computeFrameMetrics(const LayoutMetrics& layout,
                                                 const Eigen::Vector<Real, kVariableNumber>& latest_residual,
                                                 const int residual_step, const Clock::time_point now) const {
    FrameMetrics f{};
    f.badge_ = this->getPhaseBadgeStyle();

    const double phase_wall_s = std::chrono::duration<double>(now - this->phase_start_).count();
    f.solver_wall_s_ = (this->phase_ == PhaseEnum::Solver) ? phase_wall_s : this->solver_elapsed_s_;
    f.view_wall_s_ = (this->phase_ == PhaseEnum::View) ? phase_wall_s : this->view_elapsed_s_;
    f.cur_rate_ = this->history_.computeThroughput(this->current_step_, this->iteration_start_, f.solver_wall_s_);
    f.avg_rate_ =
        this->history_.computeAverageThroughput(this->current_step_, this->iteration_start_, f.solver_wall_s_);
    f.view_rate_ = (f.view_wall_s_ > 1.0e-9 && this->snapshot_completed_ > 0)
                       ? static_cast<double>(this->snapshot_completed_) / f.view_wall_s_
                       : 0.0;

    if (this->phase_ == PhaseEnum::Mesh) {
      f.active_wall_s_ = this->mesh_elapsed_s_;
      f.progress_fraction_ = this->mesh_ready_ ? 1.0 : 0.0;
    } else if (this->phase_ == PhaseEnum::Solver || this->phase_ == PhaseEnum::SolverFinished) {
      f.active_wall_s_ = f.solver_wall_s_;
      const int total = this->iteration_end_ - this->iteration_start_;
      f.progress_fraction_ = (total > 0)
                                 ? std::clamp(static_cast<double>(this->current_step_ - this->iteration_start_) /
                                                  static_cast<double>(total),
                                              0.0, 1.0)
                                 : 0.0;
      if (this->phase_ == PhaseEnum::SolverFinished) {
        f.eta_text_ = "00:00:00";
      } else if (f.cur_rate_ > 0.0 && this->current_step_ < this->iteration_end_) {
        f.eta_text_ =
            TuiFormat::formatDuration(static_cast<double>(this->iteration_end_ - this->current_step_) / f.cur_rate_);
      }
    } else {
      f.active_wall_s_ = f.view_wall_s_;
      f.progress_fraction_ =
          (this->snapshot_total_ > 0)
              ? std::clamp(static_cast<double>(this->snapshot_completed_) / static_cast<double>(this->snapshot_total_),
                           0.0, 1.0)
              : 1.0;
      if (this->phase_ == PhaseEnum::ViewFinished || this->snapshot_completed_ >= this->snapshot_total_) {
        f.eta_text_ = "00:00:00";
      } else if (f.view_rate_ > 0.0) {
        f.eta_text_ = TuiFormat::formatDuration(static_cast<double>(this->snapshot_total_ - this->snapshot_completed_) /
                                                f.view_rate_);
      }
    }

    if (residual_step >= 0) {
      for (int v = 0; v < kVariableNumber; v++) {
        const Real val = latest_residual(v);
        if (std::isfinite(val)) {
          if (f.min_var_ < 0 || val < latest_residual(f.min_var_)) {
            f.min_var_ = v;
          }
          if (f.max_var_ < 0 || val > latest_residual(f.max_var_)) {
            f.max_var_ = v;
          }
        }
        const TrendEnum trend = this->history_.computeTrend(v);
        f.trends_[static_cast<std::size_t>(v)] = trend;
        if (trend == TrendEnum::Decreasing) {
          f.dec_count_++;
        } else if (trend == TrendEnum::Increasing) {
          f.inc_count_++;
        } else {
          f.stag_count_++;
        }
      }
    }

    const int left_inner_w = layout.left_outer_w_ - 2;
    const int residual_inner_h = layout.residual_h_ - 2 - (layout.show_inline_legend_ ? 1 : 0);
    f.plot_w_ = left_inner_w - kLeftAxisWidth - 1;
    f.plot_h_ = residual_inner_h - 2;
    f.can_plot_ = (!layout.compact_mode_) && f.plot_w_ >= 2 && f.plot_h_ >= 2;
    if (f.can_plot_) {
      this->computeHorizontalRange(f.x_min_, f.x_max_);
    }
    return f;
  }

  void appendAxisTick(const std::string_view label, const bool right_align_5) {
    TerminalPalette::appendFg(this->frame_buffer_, TerminalPalette::kMutedFg, this->color_mode_);
    if (right_align_5 && label.size() <= 5U) {
      std::format_to(std::back_inserter(this->frame_buffer_), " {:>5} ", label);
    } else {
      std::format_to(std::back_inserter(this->frame_buffer_), "{:>6} ", TerminalBox::truncateRightAscii(label, 6));
    }
    TerminalPalette::appendFg(this->frame_buffer_, TerminalPalette::kDividerFg, this->color_mode_);
    this->frame_buffer_.append("┤");
  }

  void appendAxisBlank() {
    this->frame_buffer_.append("       ");
    TerminalPalette::appendFg(this->frame_buffer_, TerminalPalette::kDividerFg, this->color_mode_);
    this->frame_buffer_.append("│");
  }

  static void appendTrendGlyph(TerminalLine& line, const TrendEnum trend) {
    if (trend == TrendEnum::Decreasing) {
      line.appendGlyph("▼", 1, TerminalPalette::kGoodFg, true);
    } else if (trend == TrendEnum::Increasing) {
      line.appendGlyph("▲", 1, TerminalPalette::kBadFg, true);
    } else {
      line.appendGlyph("▶", 1, TerminalPalette::kWarnFg);
    }
  }

  static void appendVariablePrefix(TerminalLine& line, const int var_index, const int extra_gap) {
    const std::string_view var_name = getConservedVariableName<SimulationControl>(var_index);
    const RgbColor var_color = getConservedVariableRgb<SimulationControl>(var_index);
    line.appendSpaces(1);
    line.appendGlyph("■", 1, var_color);
    line.appendSpaces(1);
    line.appendText(var_name, var_color, true, false);
    line.appendSpaces(5 - static_cast<int>(var_name.size()) + extra_gap);
  }

  static void appendResidualValue(TerminalLine& line, const Real value, const int col_width) {
    const bool finite = std::isfinite(value);
    const std::string text = finite ? std::format("{:.2e}", value) : std::string{formatNonfiniteValue(value)};
    const std::string fitted = TerminalBox::truncateRightAscii(text, col_width);
    line.appendText(fitted, finite ? TerminalPalette::kInkFg : TerminalPalette::kBadFg, true, false);
    line.appendSpaces(col_width - static_cast<int>(fitted.size()) + 1);
  }

  [[nodiscard]] double computeResidualMeterFraction(const Real value) const {
    if (!std::isfinite(value) || value <= 0.0_r) {
      return 0.0;
    }
    const double span = static_cast<double>(this->y_hi_ - this->y_lo_);
    return std::clamp((std::log10(static_cast<double>(value)) - static_cast<double>(this->y_lo_)) / span, 0.05, 1.0);
  }

  void appendPrimaryStatusContent(TerminalLine& line, const FrameMetrics& frame) const {
    const bool roomy = line.remaining_ >= 106;
    const int pad = roomy ? 2 : 1;

    line.appendSpaces(1);
    line.appendBadge(frame.badge_.glyph_, frame.badge_.label_, frame.badge_.fg_, frame.badge_.bg_);
    line.appendSpaces(pad);

    if (this->phase_ == PhaseEnum::Mesh) {
      line.appendText("Nodes ", TerminalPalette::kMutedFg);
      line.appendText(std::to_string(this->node_number_), TerminalPalette::kInkFg, true);
      line.appendSep(2);
      line.appendText("Elems ", TerminalPalette::kMutedFg);
      line.appendText(std::to_string(this->volume_element_number_), TerminalPalette::kInkFg, true);
      line.appendSep(2);
      line.appendText("Wall ", TerminalPalette::kMutedFg);
      line.appendText(TuiFormat::formatDuration(this->mesh_elapsed_s_), TerminalPalette::kInkFg, true);
      return;
    }

    if (this->phase_ == PhaseEnum::Solver || this->phase_ == PhaseEnum::SolverFinished) {
      const Real sim_time =
          this->time_start_ + static_cast<Real>(this->current_step_ - this->iteration_start_) * this->delta_time_;
      const std::string rate_text = (frame.cur_rate_ > 0.0) ? std::format("{:.1f} st/s", frame.cur_rate_) : "-- st/s";

      line.appendText("Step ", TerminalPalette::kMutedFg);
      line.appendText(std::format("{}/{}", this->current_step_, this->iteration_end_), TerminalPalette::kInkFg, true);
      if (line.remaining_ > 20) {
        line.appendSep(pad);
        line.appendText("t ", TerminalPalette::kMutedFg);
        line.appendText(std::format("{:.3e}", sim_time), TerminalPalette::kInkFg, true);
        line.appendSpaces(pad);
        line.appendText("dt ", TerminalPalette::kMutedFg);
        line.appendText(std::format("{:.1e}", this->delta_time_), TerminalPalette::kInkFg);
      }
      if (line.remaining_ > 24) {
        line.appendSep(pad);
        line.appendText("Wall ", TerminalPalette::kMutedFg);
        line.appendText(TuiFormat::formatDuration(frame.solver_wall_s_), TerminalPalette::kInkFg, true);
        line.appendSpaces(pad);
        line.appendText("ETA ", TerminalPalette::kMutedFg);
        line.appendText(frame.eta_text_, TerminalPalette::kHighlightFg, true);
      }
      if (line.remaining_ > 12) {
        line.appendSep(pad);
        line.appendText(rate_text, TerminalPalette::kBoxResidual, true);
      }
      return;
    }

    const std::string rate_text =
        (frame.view_rate_ > 0.0) ? std::format("{:.1f} snap/s", frame.view_rate_) : "-- snap/s";
    line.appendText("Snap ", TerminalPalette::kMutedFg);
    line.appendText(std::format("{}/{}", this->snapshot_completed_, this->snapshot_total_), TerminalPalette::kInkFg,
                    true);
    line.appendSep(pad);
    line.appendText("Step ", TerminalPalette::kMutedFg);
    line.appendText(std::format("{}/{}", this->current_step_, this->iteration_end_), TerminalPalette::kInkFg);
    line.appendSep(pad);
    line.appendText("Wall ", TerminalPalette::kMutedFg);
    line.appendText(TuiFormat::formatDuration(frame.view_wall_s_), TerminalPalette::kInkFg, true);
    line.appendSpaces(pad);
    line.appendText("ETA ", TerminalPalette::kMutedFg);
    line.appendText(frame.eta_text_, TerminalPalette::kHighlightFg, true);
    if (line.remaining_ > 12) {
      line.appendSep(pad);
      line.appendText(rate_text, TerminalPalette::kWarnFg, true);
    }
  }

  void appendHeaderDetailContent(TerminalLine& line) const {
    line.appendSpaces(2);
    line.appendText("Model ", TerminalPalette::kMutedFg);
    line.appendText(this->scheme_label_, TerminalPalette::kInkFg, true);
    line.appendSpaces(1);
    line.appendGlyph("·", 1, TerminalPalette::kDividerFg);
    line.appendSpaces(1);
    line.appendText(getTimeIntegrationShortName<SimulationControl>(), TerminalPalette::kHighlightFg, true);

    line.appendSep(2);
    line.appendText("Mesh ", TerminalPalette::kMutedFg);
    line.appendText(std::format("{} elems", this->volume_element_number_), TerminalPalette::kInkFg, true);
    line.appendSpaces(1);
    line.appendGlyph("·", 1, TerminalPalette::kDividerFg);
    line.appendSpaces(1);
    line.appendText(std::format("{} nodes", this->node_number_), TerminalPalette::kInkFg);
    line.appendSpaces(1);
    line.appendGlyph("·", 1, TerminalPalette::kDividerFg);
    line.appendSpaces(1);
    line.appendText(std::is_same_v<Real, double> ? "f64" : "f32", TerminalPalette::kMutedFg, true);

    const std::filesystem::path& active_out = this->activeOutputDirectory();
    if (!active_out.empty() && line.remaining_ > 14) {
      line.appendSep(2);
      line.appendText("Out ", TerminalPalette::kMutedFg);
      line.appendText(TuiFormat::shortenPath(active_out), TerminalPalette::kSubtleFg);
    }
  }

  void appendHeaderCard(const LayoutMetrics& layout, const FrameMetrics& frame) {
    const std::string title = std::format("SubrosaDG {}", this->version_label_);
    TerminalBox::appendTopBorder(this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_, "",
                                 title, this->case_name_, this->device_name_);
    this->frame_buffer_.append("\033[K\n");

    {
      TerminalBox::Row line{this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_, true};
      this->appendPrimaryStatusContent(line, frame);
    }
    this->frame_buffer_.append("\033[K\n");

    if (layout.header_h_ >= 4) {
      {
        TerminalBox::Row line{this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_, true};
        this->appendHeaderDetailContent(line);
      }
      this->frame_buffer_.append("\033[K\n");
    }

    std::string left_footer;
    if (layout.header_h_ >= 4) {
      if (this->cfl_ > 0.0_r) {
        left_footer = std::format("CFL {:.2f} | err/{} | mesh {}", this->cfl_, this->error_output_interval_,
                                  TuiFormat::formatDuration(this->mesh_elapsed_s_));
      } else {
        left_footer = std::format("err/{} | mesh {}", this->error_output_interval_,
                                  TuiFormat::formatDuration(this->mesh_elapsed_s_));
      }
    } else {
      left_footer = std::format("{} | {} elems | {}", this->scheme_label_, this->volume_element_number_,
                                std::is_same_v<Real, double> ? "f64" : "f32");
    }

    std::string_view stage_footer = "stage 1/3: Mesh";
    if (this->solver_failed_) {
      stage_footer = "solver diverged";
    } else if (this->phase_ == PhaseEnum::Solver) {
      stage_footer = "stage 2/3: Solve";
    } else if (this->phase_ == PhaseEnum::SolverFinished) {
      stage_footer = "stage 2/3: Solved";
    } else if (this->phase_ == PhaseEnum::View) {
      stage_footer = "stage 3/3: View";
    } else if (this->phase_ == PhaseEnum::ViewFinished) {
      stage_footer = "pipeline complete";
    }

    TerminalBox::appendBottomBorder(this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_,
                                    left_footer, stage_footer);
    this->frame_buffer_.append("\033[K\n");
  }

  void appendResidualCardRow(const int local_row, const LayoutMetrics& layout, const FrameMetrics& frame,
                             const std::span<const RgbColor> palette_span,
                             const Eigen::Vector<Real, kVariableNumber>& latest_residual, const int residual_step) {
    const int outer_w = layout.left_outer_w_;
    const int inner_w = outer_w - 2;

    if (local_row == 0) {
      const std::string range_pill =
          std::format("[{}..{}]", TuiFormat::formatDecade(this->y_lo_), TuiFormat::formatDecade(this->y_hi_));
      if (!layout.show_inline_legend_) {
        static constexpr std::array<std::string_view, static_cast<std::size_t>(kVariableNumber)> kVarNames =
            CommandLineTui::getVariableNames();
        TerminalBox::appendTopBorderWithLegend(this->frame_buffer_, outer_w, TerminalPalette::kBoxResidual,
                                               this->color_mode_, TuiFormat::kSupTags[0], "residual (log10)",
                                               std::span<const std::string_view>{kVarNames}, palette_span, range_pill);
      } else {
        TerminalBox::appendTopBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxResidual, this->color_mode_,
                                     TuiFormat::kSupTags[0], "residual (log10)", {}, range_pill);
      }
      return;
    }
    if (local_row == layout.residual_h_ - 1) {
      const std::string left_pill = std::format("step [{}..{}]", frame.x_min_, frame.x_max_);
      const std::string right_pill =
          std::format("span {} dec | {} st/bkt", this->y_hi_ - this->y_lo_, this->history_.samples_per_bucket_);
      TerminalBox::appendBottomBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxResidual, this->color_mode_,
                                      left_pill, right_pill);
      return;
    }

    int content_row = local_row - 1;
    if (layout.show_inline_legend_) {
      if (content_row == 0) {
        TerminalBox::Row line{this->frame_buffer_, outer_w, TerminalPalette::kBoxResidual, this->color_mode_};
        line.appendSpaces(1);
        for (int v = 0; v < kVariableNumber; v++) {
          if (v > 0) {
            line.appendSpaces(2);
          }
          const RgbColor vc = getConservedVariableRgb<SimulationControl>(v);
          line.appendGlyph("■", 1, vc);
          line.appendSpaces(1);
          line.appendText(getConservedVariableName<SimulationControl>(v), vc, true);
          if (residual_step >= 0 && line.remaining_ >= 9) {
            line.appendSpaces(1);
            const Real val = latest_residual(v);
            if (std::isfinite(val)) {
              line.appendText(std::format("{:.1e}", val), TerminalPalette::kInkFg);
            } else {
              line.appendText(formatNonfiniteValue(val), TerminalPalette::kBadFg, true);
            }
          }
        }
        return;
      }
      content_row--;
    }

    TerminalBox::appendSideEdge(this->frame_buffer_, TerminalPalette::kBoxResidual, this->color_mode_);
    if (frame.can_plot_ && content_row < frame.plot_h_) {
      const std::size_t row_idx = static_cast<std::size_t>(content_row);
      const bool has_tick = this->y_tick_row_has_label_[row_idx] != 0U;
      if (has_tick) {
        this->appendAxisTick(TuiFormat::formatDecade(this->y_tick_row_exponent_[row_idx]), true);
      } else {
        this->appendAxisBlank();
      }
      this->canvas_.appendRow(this->frame_buffer_, content_row, palette_span, this->color_mode_, has_tick,
                              TerminalPalette::kGridFg);
      this->frame_buffer_.push_back(' ');
    } else if (frame.can_plot_ && content_row == frame.plot_h_) {
      this->frame_buffer_.append("       ");
      TerminalPalette::appendFg(this->frame_buffer_, TerminalPalette::kDividerFg, this->color_mode_);
      this->frame_buffer_.append("└");
      for (int col = 0; col < frame.plot_w_; col++) {
        this->frame_buffer_.append(this->x_axis_has_tick_[static_cast<std::size_t>(col)] != 0U ? "┬" : "─");
      }
      this->frame_buffer_.push_back(' ');
    } else if (frame.can_plot_ && content_row == frame.plot_h_ + 1) {
      TerminalPalette::appendFg(this->frame_buffer_, TerminalPalette::kMutedFg, this->color_mode_);
      this->frame_buffer_.append(this->x_label_line_);
    } else {
      this->frame_buffer_.append(static_cast<std::size_t>(inner_w), ' ');
    }
    TerminalBox::appendSideEdge(this->frame_buffer_, TerminalPalette::kBoxResidual, this->color_mode_);
  }

  void appendThroughputCardRow(const int local_row, const LayoutMetrics& layout, const FrameMetrics& frame) {
    const int outer_w = layout.left_outer_w_;
    const int speed_plot_h = layout.throughput_h_ - 2;
    const int speed_plot_w = outer_w - 2 - kLeftAxisWidth - 1;
    const int rate_count = this->history_.rate_history_.size();

    if (local_row == 0) {
      const std::string right_pill = (rate_count > 0)
                                         ? std::format("cur {:.1f} | avg {:.1f} | max {:.1f} st/s", frame.cur_rate_,
                                                       frame.avg_rate_, this->history_.rate_max_)
                                         : "waiting for samples";
      const std::string_view title = (this->phase_ == PhaseEnum::View || this->phase_ == PhaseEnum::ViewFinished)
                                         ? "throughput (solver)"
                                         : "throughput (st/s)";
      TerminalBox::appendTopBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxThroughput, this->color_mode_,
                                   TuiFormat::kSupTags[1], title, {}, right_pill);
      return;
    }

    if (local_row == layout.throughput_h_ - 1) {
      const std::string left_pill =
          (rate_count > 0) ? std::format("recent {} samples", rate_count) : "no rate samples yet";
      const std::string right_pill =
          (rate_count > 0)
              ? std::format("min {:.1f} st/s | err/{}", this->history_.rate_min_, this->error_output_interval_)
              : std::format("err/{}", this->error_output_interval_);
      TerminalBox::appendBottomBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxThroughput, this->color_mode_,
                                      left_pill, right_pill);
      return;
    }

    TerminalBox::appendSideEdge(this->frame_buffer_, TerminalPalette::kBoxThroughput, this->color_mode_);
    const int plot_row = local_row - 1;
    const int mid_row = speed_plot_h / 2;
    const bool is_top = (plot_row == 0);
    const bool is_mid = (plot_row == mid_row);
    const bool is_bot = (plot_row == speed_plot_h - 1);
    const bool has_tick = is_top || is_mid || is_bot;

    if (has_tick) {
      std::string tick_label = "0";
      if (is_top) {
        tick_label = TuiFormat::formatCompactRate(this->speed_y_max_);
      } else if (is_mid) {
        const double mid_frac = 1.0 - static_cast<double>(mid_row) / static_cast<double>(speed_plot_h - 1);
        tick_label = TuiFormat::formatCompactRate(this->speed_y_max_ * mid_frac);
      }
      this->appendAxisTick(tick_label, false);
    } else {
      this->appendAxisBlank();
    }

    if (rate_count > 0) {
      const double vertical_t = 1.0 - (static_cast<double>(plot_row) + 0.5) / static_cast<double>(speed_plot_h);
      const RgbColor row_color = TerminalPalette::interpolate3Stop(
          vertical_t, TerminalPalette::kSpeedGradBot, TerminalPalette::kSpeedGradMid, TerminalPalette::kSpeedGradTop);
      this->speed_canvas_.appendRow(this->frame_buffer_, plot_row, std::span<const RgbColor>{&row_color, 1U},
                                    this->color_mode_, has_tick, TerminalPalette::kGridFg);
    } else if (is_mid) {
      TerminalLine empty_plot{this->frame_buffer_, this->color_mode_, speed_plot_w};
      empty_plot.appendSpaces(2);
      empty_plot.appendText("Waiting for solver throughput samples...", TerminalPalette::kSubtleFg);
      empty_plot.padToEnd();
    } else {
      this->frame_buffer_.append(static_cast<std::size_t>(speed_plot_w), ' ');
    }
    this->frame_buffer_.push_back(' ');
    TerminalBox::appendSideEdge(this->frame_buffer_, TerminalPalette::kBoxThroughput, this->color_mode_);
  }

  void appendVariablesCardRow(const int local_row, const LayoutMetrics& layout, const FrameMetrics& frame,
                              const Eigen::Vector<Real, kVariableNumber>& latest_residual, const int residual_step) {
    const int outer_w = layout.side_outer_w_;
    if (local_row == 0) {
      const std::string step_pill = (residual_step >= 0) ? std::format("step {}", residual_step) : "no sample";
      TerminalBox::appendTopBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxVariables, this->color_mode_,
                                   TuiFormat::kSupTags[static_cast<std::size_t>(layout.vars_tag_)], "variables", {},
                                   step_pill);
      return;
    }
    if (local_row == layout.r1_h_ - 1) {
      TerminalBox::appendBottomBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxVariables, this->color_mode_,
                                      layout.tall_vars_ ? "log10 level vs plot" : "");
      return;
    }

    const int content_row = local_row - 1;
    TerminalBox::Row line{this->frame_buffer_, outer_w, TerminalPalette::kBoxVariables, this->color_mode_};

    if (layout.tall_vars_) {
      const int var_index = content_row / 2;
      const Real peak = this->history_.historical_max_(var_index);
      if (content_row % 2 == 0) {
        CommandLineTui::appendVariablePrefix(line, var_index, 2);
        if (residual_step < 0) {
          line.appendText("--", TerminalPalette::kSubtleFg);
          return;
        }
        const Real value = latest_residual(var_index);
        CommandLineTui::appendResidualValue(line, value, 9);
        if (const std::optional<double> drop = TuiFormat::computeDecadeDrop(peak, value); drop.has_value()) {
          const std::string drop_str = std::format("-{:.1f} dec", *drop);
          const RgbColor drop_col = (*drop >= 1.0) ? TerminalPalette::kGoodFg : TerminalPalette::kMutedFg;
          line.appendSpaces(std::max(0, 8 - static_cast<int>(drop_str.size())));
          line.appendText(drop_str, drop_col, false, false);
        } else {
          line.appendText("      --", TerminalPalette::kSubtleFg, false, false);
        }
        line.appendSpaces(std::max(1, line.remaining_ - 2));
        CommandLineTui::appendTrendGlyph(line, frame.trends_[static_cast<std::size_t>(var_index)]);
      } else {
        line.appendSpaces(3);
        const std::string peak_text = (peak > 0.0_r) ? std::format("pk {:.1e}", peak) : "pk   --  ";
        const int bar_w = std::max(line.remaining_ - static_cast<int>(peak_text.size()) - 3, 4);
        const double frac = (residual_step >= 0) ? this->computeResidualMeterFraction(latest_residual(var_index)) : 0.0;
        line.appendMeter(bar_w, frac, TerminalPalette::kMeterLow, TerminalPalette::kMeterMid,
                         TerminalPalette::kMeterHigh);
        line.appendSpaces(2);
        line.appendText(peak_text, TerminalPalette::kMutedFg);
      }
      return;
    }

    // Compact 1-row-per-variable mode for medium/short terminals.
    if (content_row < kVariableNumber) {
      CommandLineTui::appendVariablePrefix(line, content_row, 1);
      if (residual_step < 0) {
        line.appendText("--", TerminalPalette::kSubtleFg);
        return;
      }
      const Real value = latest_residual(content_row);
      CommandLineTui::appendResidualValue(line, value, 8);
      const int bar_w = line.remaining_ - 3;
      if (bar_w >= 4) {
        line.appendMeter(bar_w, this->computeResidualMeterFraction(value), TerminalPalette::kMeterLow,
                         TerminalPalette::kMeterMid, TerminalPalette::kMeterHigh);
        line.appendSpaces(1);
      } else {
        line.appendSpaces(line.remaining_ - 2);
      }
      CommandLineTui::appendTrendGlyph(line, frame.trends_[static_cast<std::size_t>(content_row)]);
    } else if (layout.r2_h_ == 0 && content_row == kVariableNumber + 1 && residual_step >= 0) {
      if (const std::optional<double> drop =
              TuiFormat::computeDecadeDrop(this->history_.historical_max_(0), latest_residual(0));
          drop.has_value()) {
        line.appendSpaces(1);
        line.appendText("rho drop  ", TerminalPalette::kMutedFg);
        line.appendText(std::format("{:.1f} dec", *drop), TerminalPalette::kGoodFg, true);
      }
    }
  }

  void appendConvergenceCardRow(const int local_row, const LayoutMetrics& layout, const FrameMetrics& frame,
                                const Eigen::Vector<Real, kVariableNumber>& latest_residual, const int residual_step) {
    const int outer_w = layout.side_outer_w_;
    if (local_row == 0) {
      TerminalBox::appendTopBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxStats, this->color_mode_,
                                   TuiFormat::kSupTags[static_cast<std::size_t>(layout.stats_tag_)], "convergence");
      return;
    }
    if (local_row == layout.r2_h_ - 1) {
      TerminalBox::appendBottomBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxStats, this->color_mode_);
      return;
    }

    const int content_row = local_row - 1;
    TerminalBox::Row line{this->frame_buffer_, outer_w, TerminalPalette::kBoxStats, this->color_mode_, true};
    switch (content_row) {
    case 0:
    case 1: {
      const int var_idx = (content_row == 0) ? frame.min_var_ : frame.max_var_;
      line.appendKeyLabel((content_row == 0) ? "Min cur" : "Max cur", 10);
      if (var_idx >= 0) {
        line.appendText(std::format("{:.2e}", latest_residual(var_idx)), TerminalPalette::kInkFg, true);
        line.appendSpaces(2);
        line.appendText(getConservedVariableName<SimulationControl>(var_idx),
                        getConservedVariableRgb<SimulationControl>(var_idx), true);
      } else {
        line.appendText("--", TerminalPalette::kSubtleFg);
      }
      break;
    }
    case 2: {
      line.appendKeyLabel("Rho drop", 10);
      const Real r_max = this->history_.historical_max_(0);
      if (residual_step >= 0) {
        if (const std::optional<double> drop = TuiFormat::computeDecadeDrop(r_max, latest_residual(0));
            drop.has_value()) {
          const RgbColor drop_col = (*drop >= 1.0) ? TerminalPalette::kGoodFg : TerminalPalette::kInkFg;
          line.appendText(std::format("{:.1f} dec", *drop), drop_col, true);
          if (line.remaining_ >= 12) {
            line.appendSpaces(2);
            line.appendText(std::format("pk {:.1e}", r_max), TerminalPalette::kSubtleFg);
          }
          break;
        }
      }
      line.appendText("--", TerminalPalette::kSubtleFg);
      break;
    }
    case 3:
      line.appendKeyLabel("Best min", 10);
      if (this->history_.global_min_step_ >= 0) {
        line.appendText(std::format("{:.2e}", this->history_.global_min_residual_), TerminalPalette::kGoodFg, true);
        if (line.remaining_ >= 8) {
          line.appendSpaces(2);
          line.appendText(std::format("@{}", this->history_.global_min_step_), TerminalPalette::kMutedFg);
        }
      } else {
        line.appendText("--", TerminalPalette::kSubtleFg);
      }
      break;
    case 4:
      line.appendKeyLabel("Y-range", 10);
      line.appendText(std::format("{}..{}", TuiFormat::formatDecade(this->y_lo_), TuiFormat::formatDecade(this->y_hi_)),
                      TerminalPalette::kInkFg);
      if (line.remaining_ >= 9) {
        line.appendSpaces(1);
        line.appendText(std::format("({} dec)", this->y_hi_ - this->y_lo_), TerminalPalette::kMutedFg);
      }
      break;
    case 5:
      line.appendKeyLabel("Trends", 10);
      if (residual_step >= 0) {
        line.appendText(std::format("{} ", frame.dec_count_), TerminalPalette::kGoodFg, true);
        line.appendGlyph("▼", 1, TerminalPalette::kGoodFg, true);
        line.appendSpaces(2);
        line.appendText(std::format("{} ", frame.stag_count_), TerminalPalette::kWarnFg, true);
        line.appendGlyph("▶", 1, TerminalPalette::kWarnFg);
        line.appendSpaces(2);
        line.appendText(std::format("{} ", frame.inc_count_), TerminalPalette::kBadFg, true);
        line.appendGlyph("▲", 1, TerminalPalette::kBadFg, true);
      } else {
        line.appendText("--", TerminalPalette::kSubtleFg);
      }
      break;
    case 6:
      line.appendKeyLabel("Samples", 10);
      line.appendText(std::format("{} pts", this->history_.total_samples_), TerminalPalette::kInkFg);
      if (line.remaining_ >= 11) {
        line.appendSpaces(2);
        line.appendText(std::format("({} st/bkt)", this->history_.samples_per_bucket_), TerminalPalette::kMutedFg);
      }
      break;
    case 7:
      line.appendKeyLabel("Speed", 10);
      if (frame.cur_rate_ > 0.0) {
        line.appendText(std::format("{:.1f} st/s", frame.cur_rate_), TerminalPalette::kBoxThroughput, true);
        if (frame.avg_rate_ > 0.0 && line.remaining_ >= 10) {
          line.appendSpaces(2);
          line.appendText(std::format("avg {:.1f}", frame.avg_rate_), TerminalPalette::kMutedFg);
        }
      } else {
        line.appendText("--", TerminalPalette::kSubtleFg);
      }
      break;
    case 8:
      if (layout.r3_h_ == 0) {
        line.appendKeyLabel("Stage", 10);
        line.appendGlyph(frame.badge_.glyph_, 1, frame.badge_.fg_, true);
        line.appendSpaces(1);
        line.appendText(frame.badge_.label_, frame.badge_.fg_, true);
      }
      break;
    default:
      break;
    }
  }

  static void appendStageRow(TerminalLine& line, const std::string_view glyph, const RgbColor& glyph_color,
                             const std::string_view name, const bool active, const double elapsed_s,
                             const std::string_view detail) {
    line.appendSpaces(1);
    line.appendGlyph(glyph, 1, glyph_color, active);
    line.appendSpaces(1);
    line.appendText(name, active ? TerminalPalette::kInkFg : TerminalPalette::kSubtleFg, active, false);
    line.appendSpaces(1);
    line.appendText(active ? TuiFormat::formatDuration(elapsed_s) : "--:--:--",
                    active ? TerminalPalette::kMutedFg : TerminalPalette::kSubtleFg, false, false);
    line.appendSpaces(2);
    line.appendText(detail, active ? TerminalPalette::kInkFg : TerminalPalette::kSubtleFg);
  }

  void appendPipelineCardRow(const int local_row, const LayoutMetrics& layout, const FrameMetrics& frame) {
    const int outer_w = layout.side_outer_w_;
    if (local_row == 0) {
      TerminalBox::appendTopBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxPipeline, this->color_mode_,
                                   TuiFormat::kSupTags[static_cast<std::size_t>(layout.pipeline_tag_)],
                                   "pipeline & case");
      return;
    }
    if (local_row == layout.r3_h_ - 1) {
      TerminalBox::appendBottomBorder(this->frame_buffer_, outer_w, TerminalPalette::kBoxPipeline, this->color_mode_);
      return;
    }

    const int content_row = local_row - 1;
    TerminalBox::Row line{this->frame_buffer_, outer_w, TerminalPalette::kBoxPipeline, this->color_mode_, true};
    switch (content_row) {
    case 0: {
      const std::string detail = std::format("{} elems", this->volume_element_number_);
      CommandLineTui::appendStageRow(line, this->mesh_ready_ ? "✓" : "●",
                                     this->mesh_ready_ ? TerminalPalette::kGoodFg : TerminalPalette::kBoxHeader,
                                     "Mesh ", true, this->mesh_elapsed_s_, detail);
      break;
    }
    case 1: {
      std::string_view glyph = "○";
      RgbColor color = TerminalPalette::kSubtleFg;
      if (this->solver_failed_) {
        glyph = "✗";
        color = TerminalPalette::kBadFg;
      } else if (this->solver_completed_) {
        glyph = "✓";
        color = TerminalPalette::kGoodFg;
      } else if (this->solver_started_) {
        glyph = "●";
        color = TerminalPalette::kBoxResidual;
      }
      const std::string detail =
          this->solver_started_ ? std::format("{}/{}", this->current_step_, this->iteration_end_) : "pending";
      CommandLineTui::appendStageRow(line, glyph, color, "Solve", this->solver_started_, frame.solver_wall_s_, detail);
      break;
    }
    case 2: {
      std::string_view glyph = "○";
      RgbColor color = TerminalPalette::kSubtleFg;
      if (this->view_completed_) {
        glyph = "✓";
        color = TerminalPalette::kGoodFg;
      } else if (this->view_started_) {
        glyph = "●";
        color = TerminalPalette::kWarnFg;
      }
      const std::string detail = this->view_started_
                                     ? std::format("{}/{} snaps", this->snapshot_completed_, this->snapshot_total_)
                                     : "pending";
      CommandLineTui::appendStageRow(line, glyph, color, "View ", this->view_started_, frame.view_wall_s_, detail);
      break;
    }
    case 3:
      line.appendSpaces(1);
      line.appendDividerRule(line.remaining_, TerminalPalette::kDividerFg);
      break;
    case 4:
      line.appendKeyLabel("Case", 8);
      line.appendText(this->case_name_.empty() ? "-" : this->case_name_, TerminalPalette::kHighlightFg, true);
      break;
    case 5:
      line.appendKeyLabel("Scheme", 8);
      line.appendText(this->scheme_label_, TerminalPalette::kInkFg);
      break;
    case 6: {
      line.appendKeyLabel("Integr.", 8);
      const std::string_view prec = std::is_same_v<Real, double> ? "f64" : "f32";
      if (this->cfl_ > 0.0_r) {
        line.appendText(
            std::format("{} | CFL {:.2f} | {}", getTimeIntegrationShortName<SimulationControl>(), this->cfl_, prec),
            TerminalPalette::kInkFg);
      } else {
        line.appendText(std::format("{} | {}", getTimeIntegrationShortName<SimulationControl>(), prec),
                        TerminalPalette::kInkFg);
      }
      break;
    }
    case 7:
      line.appendKeyLabel("Nodes", 8);
      line.appendText(std::format("{} (err/{})", this->node_number_, this->error_output_interval_),
                      TerminalPalette::kInkFg);
      break;
    case 8:
      line.appendKeyLabel("Output", 8);
      line.appendText(TuiFormat::shortenPath(this->activeOutputDirectory()), TerminalPalette::kSubtleFg);
      break;
    case 9:
      line.appendKeyLabel("Device", 8);
      line.appendText(this->device_name_.empty() ? "-" : this->device_name_, TerminalPalette::kSubtleFg);
      break;
    case 10:
      line.appendKeyLabel("Build", 8);
      line.appendText(this->version_label_, TerminalPalette::kSubtleFg);
      break;
    default:
      break;
    }
  }

  void appendProgressContent(TerminalLine& line, const FrameMetrics& frame) const {
    const bool is_view = (this->phase_ == PhaseEnum::View || this->phase_ == PhaseEnum::ViewFinished);
    const RgbColor grad_start = is_view ? TerminalPalette::kViewGradStart : TerminalPalette::kSolveGradStart;
    const RgbColor grad_mid = is_view ? TerminalPalette::kViewGradMid : TerminalPalette::kSolveGradMid;
    const RgbColor grad_end = is_view ? TerminalPalette::kViewGradEnd : TerminalPalette::kSolveGradEnd;

    const std::string pct_text = std::format("{:5.1f}%", frame.progress_fraction_ * 100.0);
    line.appendSpaces(1);
    line.appendBadge(frame.badge_.glyph_, frame.badge_.label_, frame.badge_.fg_, frame.badge_.bg_);
    line.appendSpaces(2);

    const int bar_w = line.remaining_ - static_cast<int>(pct_text.size()) - 3;
    if (bar_w >= 4) {
      line.appendMeter(bar_w, frame.progress_fraction_, grad_start, grad_mid, grad_end);
      line.appendSpaces(2);
      line.appendText(pct_text, frame.badge_.fg_, true, false);
    } else {
      line.appendText(pct_text, frame.badge_.fg_, true);
    }
  }

  void appendProgressCard(const LayoutMetrics& layout, const FrameMetrics& frame) {
    const RgbColor border_color = frame.badge_.accent_;
    std::string top_right_pill;
    std::string eta_pill;
    if (this->phase_ == PhaseEnum::Mesh) {
      top_right_pill = std::format("Mesh | {} elems", this->volume_element_number_);
      eta_pill = "mesh ready";
    } else if (this->phase_ == PhaseEnum::Solver || this->phase_ == PhaseEnum::SolverFinished) {
      top_right_pill = std::format("Solve | {} / {} steps", this->current_step_, this->iteration_end_);
      eta_pill = std::format("eta {}", frame.eta_text_);
    } else {
      top_right_pill = std::format("View | {} / {} snapshots", this->snapshot_completed_, this->snapshot_total_);
      eta_pill = std::format("eta {}", frame.eta_text_);
    }
    const std::string elapsed_pill = std::format("elapsed {}", TuiFormat::formatDuration(frame.active_wall_s_));

    TerminalBox::appendTopBorder(this->frame_buffer_, layout.width_, border_color, this->color_mode_,
                                 TuiFormat::kSupTags[static_cast<std::size_t>(layout.progress_tag_)], "progress", {},
                                 top_right_pill);
    this->frame_buffer_.append("\033[K\n");

    {
      TerminalBox::Row line{this->frame_buffer_, layout.width_, border_color, this->color_mode_};
      this->appendProgressContent(line, frame);
    }
    this->frame_buffer_.append("\033[K\n");

    // Final row: omit trailing newline so the alternate screen never scrolls.
    TerminalBox::appendBottomBorder(this->frame_buffer_, layout.width_, border_color, this->color_mode_, elapsed_pill,
                                    eta_pill);
    this->frame_buffer_.append("\033[K");
  }

  void appendCompactFallback(const LayoutMetrics& layout, const FrameMetrics& frame) {
    const std::string title = std::format("SubrosaDG {}", this->version_label_);
    TerminalBox::appendTopBorder(this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_, "",
                                 title, this->case_name_);
    this->frame_buffer_.append("\033[K\n");

    {
      TerminalBox::Row line{this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_};
      this->appendPrimaryStatusContent(line, frame);
    }
    this->frame_buffer_.append("\033[K\n");

    const int extra_rows = layout.height_ - 4;
    for (int r = 0; r < extra_rows; r++) {
      {
        TerminalBox::Row line{this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_};
        if (r == 0 && extra_rows >= 2) {
          this->appendHeaderDetailContent(line);
        }
      }
      this->frame_buffer_.append("\033[K\n");
    }

    {
      TerminalBox::Row line{this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_};
      this->appendProgressContent(line, frame);
    }
    this->frame_buffer_.append("\033[K\n");

    TerminalBox::appendBottomBorder(this->frame_buffer_, layout.width_, TerminalPalette::kBoxHeader, this->color_mode_);
    this->frame_buffer_.append("\033[K");
  }

  void render(const Eigen::Vector<Real, kVariableNumber>& latest_residual, const int residual_step,
              const Clock::time_point now, const bool force) {
    if (!this->screen_.isActive() || (!force && !this->isRenderDue(now))) {
      return;
    }
    this->last_render_ = now;
    this->has_rendered_ = true;

    const TerminalScreen::Size term_size = TerminalScreen::querySize();
    const LayoutMetrics layout = this->computeLayout(std::max(term_size.width_, 4), std::max(term_size.height_, 4));

    this->updateVerticalRange();
    const FrameMetrics frame = this->computeFrameMetrics(layout, latest_residual, residual_step, now);

    if (frame.can_plot_) {
      const VerticalScale y_scale = this->computeVerticalScale(frame.plot_h_);
      this->rasterizeCurves(frame.plot_w_, frame.plot_h_, frame.x_min_, frame.x_max_, y_scale);
      this->prepareVerticalTicks(frame.plot_h_, y_scale);
      this->prepareHorizontalTicks(layout.left_outer_w_ - 2, frame.plot_w_, frame.x_min_, frame.x_max_);
    }
    if (layout.show_throughput_) {
      this->rasterizeThroughput(layout.left_outer_w_ - 2 - kLeftAxisWidth - 1, layout.throughput_h_ - 2);
    }

    static constexpr std::array<RgbColor, static_cast<std::size_t>(kVariableNumber)> kRgbPalette =
        CommandLineTui::getRgbPalette();
    const std::span<const RgbColor> palette_span{kRgbPalette};

    this->frame_buffer_.clear();
    this->frame_buffer_.append(TerminalScreen::kSyncOutputBegin);
    this->frame_buffer_.append("\033[H");
    TerminalPalette::appendCanvasInit(this->frame_buffer_, this->color_mode_);

    if (layout.compact_mode_) {
      this->appendCompactFallback(layout, frame);
    } else {
      this->appendHeaderCard(layout, frame);

      for (int row = 0; row < layout.middle_h_; row++) {
        if (layout.show_throughput_ && row >= layout.residual_h_) {
          this->appendThroughputCardRow(row - layout.residual_h_, layout, frame);
        } else {
          this->appendResidualCardRow(row, layout, frame, palette_span, latest_residual, residual_step);
        }

        if (layout.show_side_panel_) {
          if (row < layout.r1_h_) {
            this->appendVariablesCardRow(row, layout, frame, latest_residual, residual_step);
          } else if (layout.r2_h_ > 0 && row < layout.r1_h_ + layout.r2_h_) {
            this->appendConvergenceCardRow(row - layout.r1_h_, layout, frame, latest_residual, residual_step);
          } else if (layout.r3_h_ > 0) {
            this->appendPipelineCardRow(row - layout.r1_h_ - layout.r2_h_, layout, frame);
          }
        }
        this->frame_buffer_.append("\033[K\n");
      }

      this->appendProgressCard(layout, frame);
    }

    if (this->color_mode_ != ColorModeEnum::None) {
      this->frame_buffer_.append(kAnsiReset);
    }
    this->frame_buffer_.append(TerminalScreen::kSyncOutputEnd);
    TerminalScreen::writeFrame(this->frame_buffer_);
  }

  void printSummaryOnce(const Eigen::Vector<Real, kVariableNumber>& latest_residual, const int residual_step) {
    if (this->summary_printed_ || (!this->mesh_ready_ && !this->solver_started_ && !this->view_started_)) {
      return;
    }
    this->summary_printed_ = true;

    std::string summary;
    std::format_to(std::back_inserter(summary), "SubrosaDG {} | {} | {}D P{} | {} elems | {} | {}\n",
                   this->version_label_, this->case_name_.empty() ? "-" : this->case_name_,
                   SimulationControl::kDimension, SimulationControl::kPolynomialOrder, this->volume_element_number_,
                   std::is_same_v<Real, double> ? "double" : "float", this->device_name_);

    if (this->solver_started_) {
      std::string_view status = "stopped";
      if (this->solver_failed_) {
        status = "failed (non-finite residual)";
      } else if (this->solver_completed_) {
        status = "completed";
      }
      const Real sim_time =
          this->time_start_ + static_cast<Real>(this->current_step_ - this->iteration_start_) * this->delta_time_;
      std::format_to(std::back_inserter(summary), "Solver: {} | Step {}/{} (t={:.3e}, dt={:.2e}) | Wall {} | out: {}\n",
                     status, this->current_step_, this->iteration_end_, sim_time, this->delta_time_,
                     TuiFormat::formatDuration(this->solver_elapsed_s_),
                     TuiFormat::shortenPath(this->solver_output_directory_));
      if (residual_step >= 0) {
        std::format_to(std::back_inserter(summary), "Residual (step {}):", residual_step);
        for (int v = 0; v < kVariableNumber; v++) {
          const Real value = latest_residual(v);
          if (std::isfinite(value)) {
            std::format_to(std::back_inserter(summary), "  {}={:.2e}", getConservedVariableName<SimulationControl>(v),
                           value);
          } else {
            std::format_to(std::back_inserter(summary), "  {}={}", getConservedVariableName<SimulationControl>(v),
                           formatNonfiniteValue(value));
          }
        }
        summary.push_back('\n');
      }
    }

    if (this->view_started_) {
      const std::string_view status = this->view_completed_ ? "completed" : "stopped";
      std::format_to(std::back_inserter(summary), "View: {} | Snapshots {}/{} | Wall {} | out: {}\n", status,
                     this->snapshot_completed_, this->snapshot_total_, TuiFormat::formatDuration(this->view_elapsed_s_),
                     TuiFormat::shortenPath(this->view_output_directory_));
    }

    std::cout << summary << std::flush;
  }
};

template <typename SimulationControl>
struct CommandLine {
  using Clock = std::chrono::steady_clock;

  static constexpr std::chrono::seconds kProgressInterval{5};

  CommandLineEnum command_line_type_;
  Real delta_time_{0.0_r};
  Real time_start_{0.0_r};

  Clock::time_point run_start_{Clock::now()};
  Clock::time_point phase_start_{run_start_};
  Clock::time_point last_progress_{run_start_};
  int iteration_start_{0};
  int iteration_end_{0};
  int residual_step_{-1};
  int snapshot_total_{0};
  int snapshot_completed_{0};
  Isize volume_element_number_{0};
  Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> latest_residual_{
      Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>::Zero()};
  std::filesystem::path output_directory_;
  std::filesystem::path solver_output_directory_;
  std::filesystem::path mesh_file_path_;
  std::optional<CommandLineTui<SimulationControl>> tui_;

  [[nodiscard]] static constexpr std::string_view getVariableName(const int index) {
    return getConservedVariableName<SimulationControl>(index);
  }

  [[nodiscard]] static std::string getResidualHeader() {
    std::string line = std::format("|{:^13}|", "Time");
    for (int i = 0; i < SimulationControl::kConservedVariableNumber; i++) {
      line += std::format("{:^13}|", CommandLine::getVariableName(i));
    }
    return line;
  }

  [[nodiscard]] static std::string getResidualLine(
      const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& residual, const Real time_value) {
    std::string line = std::format("|{:^13.5e}|", time_value);
    for (int i = 0; i < SimulationControl::kConservedVariableNumber; i++) {
      line += std::format("{:^13.5e}|", residual(i));
    }
    return line;
  }

  [[nodiscard]] static nlohmann::ordered_json getResidualJson(
      const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& residual) {
    nlohmann::ordered_json residual_json = nlohmann::ordered_json::object();
    for (int i = 0; i < SimulationControl::kConservedVariableNumber; i++) {
      const std::string variable_name{CommandLine::getVariableName(i)};
      if (std::isfinite(residual(i))) {
        residual_json[variable_name] = residual(i);
      } else {
        residual_json[variable_name] = nullptr;
      }
    }
    return residual_json;
  }

  [[nodiscard]] static nlohmann::ordered_json getNonfiniteResidualJson(
      const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& residual) {
    nlohmann::ordered_json nonfinite_json = nlohmann::ordered_json::object();
    for (int i = 0; i < SimulationControl::kConservedVariableNumber; i++) {
      if (!std::isfinite(residual(i))) {
        nonfinite_json[std::string{CommandLine::getVariableName(i)}] = formatNonfiniteValue(residual(i));
      }
    }
    return nonfinite_json;
  }

  [[nodiscard]] static double getElapsedSeconds(const Clock::time_point start_time) {
    return std::chrono::duration<double>(Clock::now() - start_time).count();
  }

  [[nodiscard]] bool isProgressDue() const { return Clock::now() - this->last_progress_ >= kProgressInterval; }

  void emitEvent(const std::string_view event, const nlohmann::ordered_json& payload) {
    nlohmann::ordered_json record = nlohmann::ordered_json::object({
        {"event", event},
        {"elapsed_s", CommandLine::getElapsedSeconds(this->run_start_)},
    });
    record.update(payload);
    std::cout << record.dump() << '\n' << std::flush;
    this->last_progress_ = Clock::now();
  }

  [[nodiscard]] nlohmann::ordered_json getSolverEventJson(const int step) const {
    nlohmann::ordered_json event_json = nlohmann::ordered_json::object({
        {"step", step},
        {"step_end", this->iteration_end_},
        {"time", this->time_start_ + static_cast<Real>(step - this->iteration_start_) * this->delta_time_},
        {"phase_elapsed_s", CommandLine::getElapsedSeconds(this->phase_start_)},
    });
    if (this->residual_step_ < 0) {
      event_json["residual_step"] = nullptr;
      event_json["residual"] = nullptr;
    } else {
      event_json["residual_step"] = this->residual_step_;
      event_json["residual"] = CommandLine::getResidualJson(this->latest_residual_);
    }
    return event_json;
  }

  [[nodiscard]] nlohmann::ordered_json getViewEventJson() const {
    return nlohmann::ordered_json::object({
        {"snapshots_completed", this->snapshot_completed_},
        {"snapshots_total", this->snapshot_total_},
        {"phase_elapsed_s", CommandLine::getElapsedSeconds(this->phase_start_)},
    });
  }

  void diagnostic(const std::string_view level, const std::string_view phase, const std::string_view code,
                  const std::string_view message) {
    if (this->command_line_type_ == CommandLineEnum::Agent) {
      this->emitEvent(level, nlohmann::ordered_json::object({
                                 {"phase", phase},
                                 {"code", code},
                                 {"message", message},
                             }));
    } else {
      if (this->command_line_type_ == CommandLineEnum::Tui && this->tui_.has_value()) {
        this->tui_->leaveAlternateScreen();
      }
      // Fatal diagnostics remain visible even when ordinary progress is disabled.
      std::cerr << std::format("{} [{} / {}]: {}\n", level, phase, code, message) << std::flush;
    }
  }

  void initializeMesh(const std::filesystem::path& mesh_file_path) {
    this->mesh_file_path_ = mesh_file_path;
    this->phase_start_ = Clock::now();
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->tui_->setMeshFile(mesh_file_path);
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      this->emitEvent("mesh_started", nlohmann::ordered_json::object({{"mesh_file", mesh_file_path.string()}}));
    }
  }

  void finalizeMesh(const Isize node_number, const Isize volume_element_number) {
    this->volume_element_number_ = volume_element_number;
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->tui_->setMeshReady(node_number, volume_element_number, CommandLine::getElapsedSeconds(this->phase_start_));
      this->tui_->enterAlternateScreen();
      this->tui_->render(this->latest_residual_, this->residual_step_, Clock::now(), true);
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      this->emitEvent("mesh_ready", nlohmann::ordered_json::object({
                                        {"mesh_file", this->mesh_file_path_.string()},
                                        {"dimension", SimulationControl::kDimension},
                                        {"polynomial_order", SimulationControl::kPolynomialOrder},
                                        {"nodes", node_number},
                                        {"volume_elements", volume_element_number},
                                        {"phase_elapsed_s", CommandLine::getElapsedSeconds(this->phase_start_)},
                                    }));
    }
  }

  void initializeSolver(const TimeIntegration<SimulationControl>& time_integration, std::fstream& error_finout,
                        const int error_output_interval, const std::filesystem::path& output_directory = {}) {
    this->delta_time_ = time_integration.delta_time_;
    this->time_start_ = time_integration.time_start_;
    if constexpr (SimulationControl::kInitialCondition != InitialConditionEnum::LastStep) {
      error_finout << CommandLine::getResidualHeader() << '\n'
                   << CommandLine::getResidualLine(
                          Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>::Zero(),
                          time_integration.time_start_)
                   << '\n';
    }
    this->phase_start_ = Clock::now();
    this->iteration_start_ = time_integration.iteration_start_;
    this->iteration_end_ = time_integration.iteration_end_;
    this->residual_step_ = -1;
    this->output_directory_ = output_directory;
    this->solver_output_directory_ = output_directory;
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->tui_->enterAlternateScreen();
      this->tui_->initializeSolver(time_integration.iteration_start_, time_integration.iteration_end_,
                                   time_integration.delta_time_, time_integration.time_start_, error_output_interval,
                                   output_directory, this->phase_start_,
                                   time_integration.courant_friedrichs_lewy_number_);
      this->tui_->render(this->latest_residual_, this->residual_step_, this->phase_start_, true);
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      this->emitEvent("solver_started", nlohmann::ordered_json::object({
                                            {"step_start", time_integration.iteration_start_},
                                            {"step_end", time_integration.iteration_end_},
                                            {"dt", time_integration.delta_time_},
                                            {"output_directory", output_directory.string()},
                                            {"error_file", (output_directory / "error.txt").string()},
                                            {"progress_interval_s", kProgressInterval.count()},
                                        }));
    }
  }

  void updateSolver(const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& residual,
                    std::fstream& error_finout, const int step) {
    const Real time_value = this->time_start_ + static_cast<Real>(step - this->iteration_start_) * this->delta_time_;
    error_finout << CommandLine::getResidualLine(residual, time_value) << '\n';
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->latest_residual_ = residual;
      this->residual_step_ = step;
      const Clock::time_point now = Clock::now();
      this->tui_->recordSample(step, residual, now);
      if (this->tui_->isRenderDue(now)) {
        this->tui_->render(this->latest_residual_, this->residual_step_, now, false);
      }
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      this->latest_residual_ = residual;
      this->residual_step_ = step;
      if (this->isProgressDue()) {
        this->emitEvent("solver_progress", this->getSolverEventJson(step));
      }
    }
  }

  void reportNonfiniteResidual(const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& residual,
                               const int step) {
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->latest_residual_ = residual;
      this->residual_step_ = step;
      this->diagnostic("error", "solver", "nonfinite_residual", std::format("Non-finite residual at step {}", step));
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      this->emitEvent("error", nlohmann::ordered_json::object({
                                   {"phase", "solver"},
                                   {"code", "nonfinite_residual"},
                                   {"message", "Non-finite residual detected"},
                                   {"step", step},
                                   {"variables", CommandLine::getNonfiniteResidualJson(residual)},
                               }));
    } else {
      this->diagnostic("error", "solver", "nonfinite_residual", std::format("Non-finite residual at step {}", step));
    }
  }

  void finalizeSolver(const int step, const bool completed) {
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->tui_->finalizeSolver(step, completed, CommandLine::getElapsedSeconds(this->phase_start_));
      if (completed) {
        this->tui_->render(this->latest_residual_, this->residual_step_, Clock::now(), true);
      } else {
        this->tui_->leaveAlternateScreen();
        this->tui_->printSummaryOnce(this->latest_residual_, this->residual_step_);
      }
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      nlohmann::ordered_json event_json = this->getSolverEventJson(step);
      event_json["status"] = completed ? "completed" : "failed";
      event_json["reason"] = completed ? "reached_end" : "nonfinite_residual";
      event_json["error_file"] = (this->solver_output_directory_ / "error.txt").string();
      this->emitEvent("solver_finished", event_json);
    }
  }

  void initializeView(const int snapshot_total, const std::filesystem::path& output_directory = {}) {
    this->phase_start_ = Clock::now();
    this->snapshot_total_ = snapshot_total;
    this->snapshot_completed_ = 0;
    this->output_directory_ = output_directory;
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->tui_->enterAlternateScreen();
      this->tui_->initializeView(snapshot_total, output_directory, this->phase_start_);
      this->tui_->render(this->latest_residual_, this->residual_step_, this->phase_start_, true);
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      this->emitEvent("view_started", nlohmann::ordered_json::object({
                                          {"snapshots_total", snapshot_total},
                                          {"output_directory", output_directory.string()},
                                      }));
    }
  }

  void updateView() {
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->snapshot_completed_++;
      this->tui_->updateView(this->snapshot_completed_);
      const Clock::time_point now = Clock::now();
      if (this->tui_->isRenderDue(now)) {
        this->tui_->render(this->latest_residual_, this->residual_step_, now, false);
      }
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      this->snapshot_completed_++;
      if (this->isProgressDue()) {
        this->emitEvent("view_progress", this->getViewEventJson());
      }
    }
  }

  void finalizeView() {
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->tui_->finalizeView(CommandLine::getElapsedSeconds(this->phase_start_));
      this->tui_->render(this->latest_residual_, this->residual_step_, Clock::now(), true);
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      nlohmann::ordered_json event_json = this->getViewEventJson();
      event_json["status"] = "completed";
      event_json["output_directory"] = this->output_directory_.string();
      this->emitEvent("view_finished", event_json);
    }
  }

  explicit CommandLine(const CommandLineEnum command_line_type) : command_line_type_(command_line_type) {
    gmsh::option::setNumber("General.Terminal", 0);
    if (this->command_line_type_ == CommandLineEnum::Tui && !TerminalScreen::isInteractiveTerminal()) {
      this->command_line_type_ = CommandLineEnum::Agent;
    }
    if (this->command_line_type_ == CommandLineEnum::Tui) {
      this->tui_.emplace();
    } else if (this->command_line_type_ == CommandLineEnum::Agent) {
      gmsh::option::setNumber("General.Verbosity", 2);
      this->emitEvent("run_started", nlohmann::ordered_json::object({
                                         {"version", kSubrosaDGVersionString},
                                         {"build_type", kSubrosaDGBuildType},
                                         {"precision", std::is_same_v<Real, double> ? "double" : "float"},
                                         {"device", kDevice.get_info<sycl::info::device::name>()},
                                     }));
    }
  }

  CommandLine(const CommandLine&) = delete;
  CommandLine& operator=(const CommandLine&) = delete;
  CommandLine(CommandLine&&) = delete;
  CommandLine& operator=(CommandLine&&) = delete;

  ~CommandLine() {
    if (this->command_line_type_ == CommandLineEnum::Tui && this->tui_.has_value()) {
      this->tui_->leaveAlternateScreen();
      this->tui_->printSummaryOnce(this->latest_residual_, this->residual_step_);
    }
  }
};

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_COMMAND_LINE_CPP_
