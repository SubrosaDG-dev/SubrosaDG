/**
 * @file SystemControl.cpp
 * @brief The header file of SystemControl.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-11-07
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_SYSTEM_CONTROL_CPP_
#define SUBROSA_DG_SYSTEM_CONTROL_CPP_

#include <Eigen/Core>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <future>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

#include "Mesh/ReadControl.cpp"
#include "Solver/SolveControl.cpp"
#include "Solver/SourceTerm.cpp"
#include "Solver/TimeIntegration.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Enum.cpp"
#include "Utils/Environment.cpp"
#include "View/CommandLine.cpp"
#include "View/IOControl.cpp"
#include "View/RawBinary.cpp"

namespace SubrosaDG {

template <typename SimulationControl>
struct System {
  Environment environment_;
  CommandLine<SimulationControl> command_line_;
  Mesh<SimulationControl> mesh_;
  SourceTerm<SimulationControl> source_term_;
  TimeIntegration<SimulationControl> time_integration_;
  Solver<SimulationControl> solver_;
  View<SimulationControl> view_;
  bool time_integration_configured_{false};
  bool view_configured_{false};

#ifdef SUBROSA_DG_GPU
  MeshDevice<SimulationControl> mesh_device_;
  SourceTermDevice<SimulationControl> source_term_device_;
  SolverDevice<SimulationControl> solver_device_;
#endif  // SUBROSA_DG_GPU

  static std::string currentExceptionMessage() {
    try {
      throw;
    } catch (const std::exception& error) {
      return error.what();
    } catch (const std::string& error) {
      return error;
    } catch (...) {
      return "Unknown exception";
    }
  }

  void reportFailure(const std::string_view phase, const std::string_view code,
                     const std::string_view message) noexcept {
    try {
      this->command_line_.diagnostic("error", phase, code, message);
    } catch (...) {
      std::fputs("SubrosaDG: could not write error diagnostic\n", stderr);
    }
  }

  [[noreturn]] void stopWithFailure() noexcept {
    // std::exit does not destroy automatic objects. Finish outstanding IO explicitly
    // so a failed run cannot abandon a previously scheduled checkpoint or buffered residuals.
    try {
      if (this->solver_.write_raw_binary_future_.valid()) {
        this->solver_.write_raw_binary_future_.get();
      }
    } catch (...) {
      this->reportFailure("solver", "checkpoint_cleanup", currentExceptionMessage());
    }
    try {
      if (this->solver_.error_finout_.is_open()) {
        this->view_.finalizeSolverFinout(this->solver_.error_finout_);
      }
    } catch (...) {
      this->reportFailure("solver", "residual_cleanup", currentExceptionMessage());
    }
    std::exit(EXIT_FAILURE);
  }

  [[noreturn]] void fail(const std::string_view phase, const std::string_view code, const std::string_view message) {
    this->reportFailure(phase, code, message);
    this->stopWithFailure();
  }

  [[noreturn]] void handleException(const std::string_view phase) {
    const std::string message = currentExceptionMessage();
    bool reported = false;
    try {
      reported = this->command_line_.drainGmshDiagnostics(phase);
    } catch (...) {
      // Preserve the original failure if collecting third-party diagnostics also fails.
    }
    if (!reported) {
      this->reportFailure(phase, "exception", message);
    }
    this->stopWithFailure();
  }

  void checkGmshDiagnostics(const std::string_view phase) {
    if (this->command_line_.drainGmshDiagnostics(phase)) {
      this->stopWithFailure();
    }
  }

  void setMesh(const std::filesystem::path& mesh_file_path) try {
    this->command_line_.initializeMesh(mesh_file_path);
    this->mesh_.initializeMesh(mesh_file_path);
    this->checkGmshDiagnostics("mesh");
  } catch (...) {
    this->handleException("mesh");
  }

  void setMesh(const std::filesystem::path& mesh_file_path,
               const std::function<void(const std::filesystem::path& mesh_file_path)>& generate_mesh_function) try {
    this->command_line_.initializeMesh(mesh_file_path);
    if constexpr (SimulationControl::kInitialCondition != InitialConditionEnum::LastStep) {
      generate_mesh_function(mesh_file_path);
    }
    this->mesh_.initializeMesh(mesh_file_path);
    this->checkGmshDiagnostics("mesh");
  } catch (...) {
    this->handleException("mesh");
  }

  template <SourceTermEnum SourceTermType = SimulationControl::kSourceTerm>
    requires(SourceTermType == SourceTermEnum::Boussinesq)
  void setSourceTerm(const Real thermal_expansion_coefficient, const Real reference_temperature) try {
#ifndef SUBROSA_DG_GPU
    this->source_term_.thermal_expansion_coefficient_ = thermal_expansion_coefficient;
    this->source_term_.reference_temperature_ = reference_temperature;
#else   // SUBROSA_DG_GPU
    this->source_term_device_.thermal_expansion_coefficient_ = thermal_expansion_coefficient;
    this->source_term_device_.reference_temperature_ = reference_temperature;
#endif  // SUBROSA_DG_GPU
  } catch (...) {
    this->handleException("configuration");
  }

  template <InitialConditionEnum InitialConditionType = SimulationControl::kInitialCondition>
    requires(InitialConditionType == InitialConditionEnum::LowOrder)
  void addInitialCondition(const std::filesystem::path& initial_condition_file) try {
    this->solver_.raw_binary_path_ = initial_condition_file;
  } catch (...) {
    this->handleException("configuration");
  }

  template <int Dimension = SimulationControl::kDimension>
    requires(Dimension >= 2)
  void setRotation(const Eigen::Vector<Real, SimulationControl::kDimension>& rotation_center,
                   const Eigen::Vector<Real, 3>& angular_velocity) try {
    this->solver_.rotation_center_ = rotation_center;
    this->solver_.rotation_axis_ = angular_velocity.normalized();
    this->solver_.rotation_angular_velocity_ = angular_velocity.norm();
  } catch (...) {
    this->handleException("configuration");
  }

  template <InteriorConditionEnum InteriorConditionType>
  void addVolumeCondition(const Isize physical_index) try {
    this->mesh_.physical_.information_[static_cast<Usize>(physical_index) - 1].interior_condition_type_ =
        InteriorConditionType;
  } catch (...) {
    this->handleException("configuration");
  }

  template <BoundaryConditionEnum BoundaryConditionType>
  void addBoundaryCondition(const Isize physical_index) try {
    this->mesh_.physical_.information_[static_cast<Usize>(physical_index) - 1].boundary_condition_type_ =
        BoundaryConditionType;
  } catch (...) {
    this->handleException("configuration");
  }

  void setTimeIntegration(const Real courant_friedrichs_lewy_number, const std::pair<int, int> iteration_range = {0, 0},
                          const Real delta_time = 0.0_r) try {
    if (this->command_line_.isAgent() &&
        (iteration_range.first < 0 || iteration_range.second <= 0 || iteration_range.first > iteration_range.second ||
         !std::isfinite(delta_time) || delta_time < 0 || !std::isfinite(courant_friedrichs_lewy_number) ||
         courant_friedrichs_lewy_number <= 0)) {
      this->fail("configuration", "invalid_time_integration",
                 "Agent mode requires an explicit valid iteration range, nonnegative dt and positive CFL");
    }
    if (iteration_range.first == 0 && iteration_range.second == 0) {
      std::cout << "\nSet time integration end number: ";
      std::cin >> this->time_integration_.iteration_end_;
    } else {
      this->time_integration_.iteration_start_ = iteration_range.first;
      this->time_integration_.iteration_end_ = iteration_range.second;
    }
    this->time_integration_.iteration_ = this->time_integration_.iteration_start_;
    this->time_integration_.courant_friedrichs_lewy_number_ = courant_friedrichs_lewy_number;
    this->time_integration_.delta_time_ = delta_time;
    this->time_integration_configured_ = true;
  } catch (...) {
    this->handleException("configuration");
  }

  void setViewConfig(const std::filesystem::path& output_directory, const std::string_view output_file_name_prefix,
                     const int io_interval = 0) try {
    if (this->command_line_.isAgent() && (!this->time_integration_configured_ || io_interval == 0 || io_interval < -1 ||
                                          output_directory.empty() || output_file_name_prefix.empty())) {
      this->fail("configuration", "invalid_view_config",
                 "Agent mode requires time integration, an output path and an explicit positive IO interval (or -1)");
    }
    if (io_interval == 0) {
      std::cout << "\nSet view interval: ";
      std::cin >> this->view_.io_interval_;
      if (this->view_.io_interval_ == -1) {
        this->view_.io_interval_ = this->time_integration_.iteration_end_;
      }
    } else if (io_interval == -1) {
      this->view_.io_interval_ = this->time_integration_.iteration_end_;
    } else {
      this->view_.io_interval_ = io_interval;
    }
    this->view_.iteration_order_ = static_cast<int>(std::log10(this->time_integration_.iteration_end_) + 1);
    this->view_.output_directory_ = output_directory;
    this->view_.output_file_name_prefix_ = output_file_name_prefix;
    this->view_configured_ = true;
  } catch (...) {
    this->handleException("configuration");
  }

  void addViewVariable(const std::vector<ViewVariableEnum>& view_variable) try {
    this->view_.variable_type_ = view_variable;
  } catch (...) {
    this->handleException("configuration");
  }

  void synchronize() try {
    this->mesh_.readMeshElement();
    if constexpr (SimulationControl::kDimension >= 2) {
      this->mesh_.initializeInterfaceCandidateCache(this->solver_.rotation_center_, this->solver_.rotation_axis_);
    }
#ifdef SUBROSA_DG_GPU
    this->mesh_device_.transferMeshToDevice(this->mesh_);
#endif  // SUBROSA_DG_GPU
    if constexpr (SimulationControl::kInitialCondition == InitialConditionEnum::LowOrder) {
      RawBinaryCompress::read(this->solver_.raw_binary_path_, this->solver_.raw_binary_ss_);
    }
    if constexpr (SimulationControl::kInitialCondition == InitialConditionEnum::LastStep) {
      this->solver_.raw_binary_path_ =
          this->view_.output_directory_ /
          std::format("raw/{}_{}.zst", this->view_.output_file_name_prefix_, this->time_integration_.iteration_start_);
      RawBinaryCompress::read(this->solver_.raw_binary_path_, this->solver_.raw_binary_ss_);
    }
    this->checkGmshDiagnostics("mesh");
    this->command_line_.finalizeMesh(this->mesh_.node_number_, this->mesh_.volume_element_number_);
    this->command_line_.printInformation();
  } catch (...) {
    this->handleException("mesh");
  }

  void solve(const bool delete_dir = true) try {
    if (this->command_line_.isAgent() && (!this->time_integration_configured_ || !this->view_configured_)) {
      this->fail("configuration", "missing_configuration", "Configure time integration and output before solving");
    }
    bool diverged = false;
    this->view_.initializeSolverFinout(this->solver_.error_finout_, delete_dir);
    this->solver_.initializeSolver(this->mesh_);
#ifdef SUBROSA_DG_GPU
    this->solver_device_.transferSolverToDevice(this->solver_);
#endif  // SUBROSA_DG_GPU
    if (this->time_integration_.delta_time_ == 0.0_r) {
      this->solver_.rotateMesh(this->mesh_, this->time_integration_, 0);
      this->solver_.computeDeltaTime(this->mesh_, this->time_integration_);
    }
    if (this->command_line_.isAgent() &&
        (!std::isfinite(this->time_integration_.delta_time_) || this->time_integration_.delta_time_ <= 0)) {
      this->fail("solver", "invalid_time_step", "Computed time step must be finite and positive");
    }
    this->solver_.raw_binary_ss_ = std::stringstream();
    if constexpr (SimulationControl::kInitialCondition != InitialConditionEnum::LastStep) {
      this->solver_.writeRawBinary(
          this->mesh_, this->time_integration_,
          this->view_.output_directory_ / std::format("raw/{}_{}.zst", this->view_.output_file_name_prefix_, 0));
    } else {
      this->solver_.write_raw_binary_future_ = std::async(std::launch::async, []() {});
    }
    this->command_line_.initializeSolver(this->time_integration_, this->solver_.error_finout_,
                                         this->solver_.error_output_interval_, this->view_.output_directory_);
    for (int i = this->time_integration_.iteration_start_ + 1; i <= this->time_integration_.iteration_end_; i++) {
#ifndef SUBROSA_DG_GPU
      this->solver_.stepSolver(this->mesh_, this->source_term_, this->time_integration_);
#else   // SUBROSA_DG_GPU
      this->solver_device_.stepSolver(this->mesh_device_, this->source_term_device_, this->time_integration_);
#endif  // SUBROSA_DG_GPU
      this->time_integration_.iteration_ = i;
      if (i % this->solver_.error_output_interval_ == 0) {
#ifndef SUBROSA_DG_GPU
        this->solver_.computeRelativeError(this->mesh_);
#else   // SUBROSA_DG_GPU
        this->solver_device_.computeRelativeError(this->mesh_device_, this->solver_);
#endif  // SUBROSA_DG_GPU
        this->command_line_.updateSolver(this->solver_.relative_error_, this->solver_.error_finout_, i);
        // Check only a freshly computed sample; any NaN or infinity stops this run.
        if (!this->solver_.relative_error_.allFinite()) [[unlikely]] {
          this->command_line_.reportNonfiniteResidual(this->solver_.relative_error_, i);
          diverged = true;
          break;
        }
      }
      if (i % this->view_.io_interval_ == 0) [[unlikely]] {
        this->solver_.write_raw_binary_future_.get();
#ifdef SUBROSA_DG_GPU
        this->solver_device_.transferSolverToHost(this->solver_);
#endif  // SUBROSA_DG_GPU
        this->solver_.writeRawBinary(
            this->mesh_, this->time_integration_,
            this->view_.output_directory_ / std::format("raw/{}_{}.zst", this->view_.output_file_name_prefix_, i));
      }
    }
    this->solver_.write_raw_binary_future_.get();
    this->view_.finalizeSolverFinout(this->solver_.error_finout_);
    this->checkGmshDiagnostics("solver");
    this->command_line_.finalizeSolver(this->time_integration_.iteration_, !diverged);
    if (diverged) {
      this->stopWithFailure();
    }
  } catch (...) {
    this->handleException("solver");
  }

  void view(const bool delete_dir = true) try {
    if (this->command_line_.isAgent() && (!this->time_integration_configured_ || !this->view_configured_)) {
      this->fail("configuration", "missing_configuration",
                 "Configure time integration and output before postprocessing");
    }
    const int start = this->time_integration_.iteration_start_;
    const int end = this->time_integration_.iteration_end_;
    const int interval = this->view_.io_interval_;
    // Count the exact multiples visited by the loop, including zero when present.
    const int snapshots = end / interval - (start == 0 ? -1 : (start - 1) / interval);
    this->command_line_.initializeView(snapshots, this->view_.output_directory_ / "vtu");
    this->mesh_.resetMesh();
    this->view_.initializeViewFout(delete_dir);
    oneapi::tbb::global_control global_limit(oneapi::tbb::global_control::max_allowed_parallelism,
                                             kNumberOfPhysicalCores / 2);
    tbb::spin_mutex mtx;
    tbb::enumerable_thread_specific<ViewSolver<SimulationControl>> thread_view_solver(
        [&] { return ViewSolver<SimulationControl>(this->mesh_, this->solver_); });
    tbb::parallel_for(
        tbb::blocked_range<Isize>(this->time_integration_.iteration_start_, this->time_integration_.iteration_end_ + 1),
        [&](const tbb::blocked_range<Isize>& range) -> void {
          ViewSolver<SimulationControl>& view_solver = thread_view_solver.local();
          for (Isize i = range.begin(); i != range.end(); i++) {
            if (i % this->view_.io_interval_ == 0) {
              view_solver.raw_binary_path_ =
                  this->view_.output_directory_ / std::format("raw/{}_{}.zst", this->view_.output_file_name_prefix_, i);
              this->view_.stepView(this->mesh_, view_solver, i);
              {
                tbb::spin_mutex::scoped_lock lock(mtx);
                this->command_line_.updateView();
              }
            }
          }
        });
    this->checkGmshDiagnostics("view");
    this->command_line_.finalizeView();
  } catch (...) {
    this->handleException("view");
  }

  explicit System() : System(CommandLineEnum::Open) {}

  explicit System(const CommandLineEnum command_line_type) try : command_line_(command_line_type) {
  } catch (...) {
    // Members have already been destroyed when a constructor's handler runs.
    // Report without accessing this, and keep initialization failures out of examples too.
    try {
      const std::string message = currentExceptionMessage();
      if (command_line_type == CommandLineEnum::Agent) {
        std::cout << CommandLineJson{}
                         .add("event", "error")
                         .add("elapsed_s", 0)
                         .add("phase", "initialization")
                         .add("code", "exception")
                         .add("message", message)
                         .str()
                  << '\n'
                  << std::flush;
      } else {
        std::cerr << "error [initialization]: " << message << '\n' << std::flush;
      }
    } catch (...) {
      std::fputs("SubrosaDG initialization failed\n", stderr);
    }
    std::exit(EXIT_FAILURE);
  }
};

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_SYSTEM_CONTROL_CPP_
