/**
 * @file IOControl.cpp
 * @brief The header file of IOControl.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-11-07
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_IO_CONTROL_CPP_
#define SUBROSA_DG_IO_CONTROL_CPP_

#include <Eigen/Core>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Mesh/ReadControl.cpp"
#include "Solver/SimulationControl.cpp"
#include "Solver/SolveControl.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Enum.cpp"

namespace SubrosaDG {

template <typename ElementTrait, typename SimulationControl>
struct ViewVariable;

struct VtuLz4Writer;

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementViewSolver {
  Eigen::Array<ViewVariable<VolumeElementTrait, SimulationControl>, Eigen::Dynamic, 1> view_variable_;

  inline void computeVolumeElementViewVariable(
      const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver);
};

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementViewSolver {
  Eigen::Array<ViewVariable<AdjacencyElementTrait, SimulationControl>, Eigen::Dynamic, 1> view_variable_;
  Eigen::Matrix<Real, SimulationControl::kDimension, Eigen::Dynamic> force_;

  template <typename VolumeElementTrait>
  inline void computeAdjacencyPerElementViewVariable(const Mesh<SimulationControl>& mesh,
                                                     const Solver<SimulationControl>& solver,
                                                     Isize element_local_index);

  inline void computeAdjacencyElementViewVariable(const Mesh<SimulationControl>& mesh,
                                                  const Solver<SimulationControl>& solver);
};

template <typename SimulationControl, int Dimension>
struct ViewSolverData;

template <typename SimulationControl>
struct ViewSolverData<SimulationControl, 1> {
  AdjacencyElementViewSolver<AdjacencyPointTrait<SimulationControl::kPolynomialOrder>, SimulationControl> point_;
  VolumeElementViewSolver<VolumeLineTrait<SimulationControl::kPolynomialOrder>, SimulationControl> line_;
};

template <typename SimulationControl>
struct ViewSolverData<SimulationControl, 2> {
  AdjacencyElementViewSolver<AdjacencyLineTrait<SimulationControl::kPolynomialOrder>, SimulationControl> line_;
  VolumeElementViewSolver<VolumeTriangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> triangle_;
  VolumeElementViewSolver<VolumeQuadrangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> quadrangle_;
};

template <typename SimulationControl>
struct ViewSolverData<SimulationControl, 3> {
  AdjacencyElementViewSolver<AdjacencyTriangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> triangle_;
  AdjacencyElementViewSolver<AdjacencyQuadrangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl>
      quadrangle_;
  VolumeElementViewSolver<VolumeTetrahedronTrait<SimulationControl::kPolynomialOrder>, SimulationControl> tetrahedron_;
  VolumeElementViewSolver<VolumePyramidTrait<SimulationControl::kPolynomialOrder>, SimulationControl> pyramid_;
  VolumeElementViewSolver<VolumeHexahedronTrait<SimulationControl::kPolynomialOrder>, SimulationControl> hexahedron_;
};

template <typename SimulationControl>
struct ViewSolver : ViewSolverData<SimulationControl, SimulationControl::kDimension> {
  Real time_;

  template <typename VolumeElementTrait>
  static VolumeElementViewSolver<VolumeElementTrait, SimulationControl> ViewSolver::* getVolumeElement() {
    if constexpr (SimulationControl::kDimension == 1) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Line) {
        return &ViewSolver::line_;
      }
    } else if constexpr (SimulationControl::kDimension == 2) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Triangle) {
        return &ViewSolver::triangle_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Quadrangle) {
        return &ViewSolver::quadrangle_;
      }
    } else if constexpr (SimulationControl::kDimension == 3) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Tetrahedron) {
        return &ViewSolver::tetrahedron_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
        return &ViewSolver::pyramid_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Hexahedron) {
        return &ViewSolver::hexahedron_;
      }
    }
    return nullptr;
  }

  template <typename AdjacencyElementTrait>
  static AdjacencyElementViewSolver<AdjacencyElementTrait, SimulationControl> ViewSolver::* getAdjacencyElement() {
    if constexpr (SimulationControl::kDimension == 1) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Point) {
        return &ViewSolver::point_;
      }
    } else if constexpr (SimulationControl::kDimension == 2) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line) {
        return &ViewSolver::line_;
      }
    } else if constexpr (SimulationControl::kDimension == 3) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Triangle) {
        return &ViewSolver::triangle_;
      } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
        return &ViewSolver::quadrangle_;
      }
    }
  }

  inline void computeViewVariable(const Mesh<SimulationControl>& mesh, const Solver<SimulationControl>& solver);

  ViewSolver(const Mesh<SimulationControl>& mesh) {
    if constexpr (SimulationControl::kDimension == 1) {
      this->line_.view_variable_.resize(mesh.line_.number_);
      this->point_.view_variable_.resize(mesh.point_.boundary_number_);
    } else if constexpr (SimulationControl::kDimension == 2) {
      if constexpr (HasTriangle<SimulationControl::kMeshModel>) {
        this->triangle_.view_variable_.resize(mesh.triangle_.number_);
      }
      if constexpr (HasQuadrangle<SimulationControl::kMeshModel>) {
        this->quadrangle_.view_variable_.resize(mesh.quadrangle_.number_);
      }
      this->line_.view_variable_.resize(mesh.line_.boundary_number_);
      this->line_.force_.resize(Eigen::NoChange, mesh.line_.boundary_number_);
      this->line_.force_.setZero();
    } else if constexpr (SimulationControl::kDimension == 3) {
      if constexpr (HasTetrahedron<SimulationControl::kMeshModel>) {
        this->tetrahedron_.view_variable_.resize(mesh.tetrahedron_.number_);
      }
      if constexpr (HasPyramid<SimulationControl::kMeshModel>) {
        this->pyramid_.view_variable_.resize(mesh.pyramid_.number_);
      }
      if constexpr (HasHexahedron<SimulationControl::kMeshModel>) {
        this->hexahedron_.view_variable_.resize(mesh.hexahedron_.number_);
      }
      if constexpr (HasAdjacencyTriangle<SimulationControl::kMeshModel>) {
        this->triangle_.view_variable_.resize(mesh.triangle_.boundary_number_);
        this->triangle_.force_.resize(Eigen::NoChange, mesh.triangle_.boundary_number_);
        this->triangle_.force_.setZero();
      }
      if constexpr (HasAdjacencyQuadrangle<SimulationControl::kMeshModel>) {
        this->quadrangle_.view_variable_.resize(mesh.quadrangle_.boundary_number_);
        this->quadrangle_.force_.resize(Eigen::NoChange, mesh.quadrangle_.boundary_number_);
        this->quadrangle_.force_.setZero();
      }
    }
  }
};

template <typename SimulationControl>
[[nodiscard]] constexpr bool isVectorViewVariable(const ViewVariableEnum variable) {
  return (SimulationControl::kDimension >= 2) &&
         (variable == ViewVariableEnum::Velocity || variable == ViewVariableEnum::MachNumber ||
          variable == ViewVariableEnum::HeatFlux ||
          (variable == ViewVariableEnum::Vorticity && SimulationControl::kDimension == 3));
}

template <typename SimulationControl>
struct ViewPieceBuffer {
  Eigen::Matrix<Real, 3, Eigen::Dynamic> node_coordinate_;
  Eigen::Array<Eigen::Vector<Real, Eigen::Dynamic>, Eigen::Dynamic, 1> node_variable_;
  Eigen::Vector<std::int64_t, Eigen::Dynamic> element_connectivity_;
  Eigen::Vector<std::int64_t, Eigen::Dynamic> element_offset_;
  Eigen::Vector<std::uint8_t, Eigen::Dynamic> element_type_;

  template <typename ElementTrait>
  void resize(const Isize element_number, const std::vector<ViewVariableEnum>& variable_type) {
    const Isize node_number = element_number * ElementTrait::kAllNodeNumber;
    const Isize vtk_node_number = element_number * ElementTrait::kVtkAllNodeNumber;
    const Isize vtk_element_number = element_number * ElementTrait::kVtkElementNumber;
    this->node_coordinate_.resize(Eigen::NoChange, node_number);
    if constexpr (SimulationControl::kDimension < 3) {
      this->node_coordinate_.setZero();
    }
    this->node_variable_.resize(static_cast<Isize>(variable_type.size()));
    for (Isize i = 0; std::cmp_less(i, variable_type.size()); i++) {
      const ViewVariableEnum variable = variable_type[static_cast<Usize>(i)];
      this->node_variable_(i).resize(isVectorViewVariable<SimulationControl>(variable) ? 3 * node_number : node_number);
    }
    this->element_connectivity_.resize(vtk_node_number);
    this->element_offset_.resize(vtk_element_number);
    this->element_type_.resize(vtk_element_number);
  }
};

template <typename SimulationControl>
struct View {
  int io_interval_;
  int iteration_order_;
  std::filesystem::path output_directory_;
  std::string output_file_name_prefix_;
  std::vector<ViewVariableEnum> variable_type_;

  [[nodiscard]] inline std::string getBaseName(std::string_view physical_name, /*const*/ int step) const;

  template <typename ElementTrait>
  inline void accumulateNodeVariable(
      const ViewVariable<ElementTrait, SimulationControl>& view_variable,
      Eigen::Array<Eigen::Vector<Real, Eigen::Dynamic>, Eigen::Dynamic, 1>& node_variable,
      /*const*/ Isize node_index, /*const*/ Isize column) const;

  template <typename VolumeElementTrait>
  inline void writeVolumePiece(
      const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
      const VolumeElementViewSolver<VolumeElementTrait, SimulationControl>& volume_element_view_solver,
      VtuLz4Writer& writer) const;

  template <typename AdjacencyElementTrait>
  inline void writeAdjacencyPiece(
      const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh,
      const AdjacencyElementViewSolver<AdjacencyElementTrait, SimulationControl>& adjacency_element_view_solver,
      const std::vector<Isize>& boundary_indices, VtuLz4Writer& writer) const;

  template <typename AdjacencyElementTrait>
  [[nodiscard]] inline Eigen::Vector<Real, SimulationControl::kDimension> computeBoundaryForce(
      const AdjacencyElementViewSolver<AdjacencyElementTrait, SimulationControl>& adjacency_element_view_solver,
      const std::vector<Isize>& boundary_indices) const;

  inline void writeVolumeView(const Mesh<SimulationControl>& mesh, const ViewSolver<SimulationControl>& view_solver,
                              const std::string& base_name, /*const*/ int step) const;

  inline void writeAdjacencyView(const Mesh<SimulationControl>& mesh, const ViewSolver<SimulationControl>& view_solver,
                                 const PhysicalInformation& physical_information, const std::string& base_name,
                                 /*const*/ int step) const;

  inline void stepView(Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver,
                       ViewSolver<SimulationControl>& view_solver,
                       /*const*/ int step);

  void initializeSolverFinout(std::fstream& error_finout, const bool delete_dir) {
    const std::filesystem::path raw_output_directory = this->output_directory_ / "raw";
    std::ios::openmode open_mode = std::ios::in | std::ios::out;
    if (delete_dir && SimulationControl::kInitialCondition != InitialConditionEnum::LastStep) {
      if (std::filesystem::exists(raw_output_directory)) {
        std::filesystem::remove_all(raw_output_directory);
      }
      std::filesystem::create_directories(raw_output_directory);
      open_mode |= std::ios::trunc;
    } else {
      if (!std::filesystem::exists(raw_output_directory)) {
        std::filesystem::create_directories(raw_output_directory);
      }
      open_mode |= std::ios::app;
    }
    error_finout.exceptions(std::ios::failbit | std::ios::badbit);
    error_finout.open((this->output_directory_ / "error.txt").string(), open_mode);
    error_finout.setf(std::ios::left, std::ios::adjustfield);
    error_finout.setf(std::ios::scientific, std::ios::floatfield);
  }

  void finalizeSolverFinout(std::fstream& error_finout) { error_finout.close(); }

  void initializeViewFout(const bool delete_dir) {
    const std::filesystem::path view_output_directory = this->output_directory_ / "vtu";
    if (delete_dir && SimulationControl::kInitialCondition != InitialConditionEnum::LastStep) {
      if (std::filesystem::exists(view_output_directory)) {
        std::filesystem::remove_all(view_output_directory);
      }
      std::filesystem::create_directories(view_output_directory);
    } else {
      if (!std::filesystem::exists(view_output_directory)) {
        std::filesystem::create_directories(view_output_directory);
      }
    }
  }
};

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_IO_CONTROL_CPP_
