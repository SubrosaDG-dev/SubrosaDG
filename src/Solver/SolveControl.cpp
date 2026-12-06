/**
 * @file SolveControl.cpp
 * @brief The header file of SubrosaDG solve control.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-11-09
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_SOLVE_CONTROL_CPP_
#define SUBROSA_DG_SOLVE_CONTROL_CPP_

#include <Eigen/Core>
#include <filesystem>
#include <fstream>
#include <future>
#include <sstream>
#include <type_traits>
#include <utility>

#include "Mesh/ReadControl.cpp"
#include "Solver/SimulationControl.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Concept.cpp"
#include "Utils/Enum.cpp"

namespace SubrosaDG {

template <typename SimulationControl, SourceTermEnum SourceTermType = SimulationControl::kSourceTerm>
struct SourceTerm;
template <typename SimulationControl, SourceTermEnum SourceTermType = SimulationControl::kSourceTerm>
struct SourceTermDevice;
template <typename SimulationControl, TimeIntegrationEnum TimeIntegrationType = SimulationControl::kTimeIntegration>
struct TimeIntegration;
template <typename SimulationControl>
struct Solver;
template <typename SimulationControl>
struct SolverDevice;
template <typename SimulationControl>
struct ViewSolver;

template <typename SimulationControl, typename Callback>
inline void forEachVolumeElementType(Callback&& callback) {
  if constexpr (SimulationControl::kDimension == 1) {
    callback.template operator()<VolumeLineTrait<SimulationControl::kPolynomialOrder>>();
  } else if constexpr (SimulationControl::kDimension == 2) {
    if constexpr (HasTriangle<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumeTriangleTrait<SimulationControl::kPolynomialOrder>>();
    }
    if constexpr (HasQuadrangle<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumeQuadrangleTrait<SimulationControl::kPolynomialOrder>>();
    }
  } else if constexpr (SimulationControl::kDimension == 3) {
    if constexpr (HasTetrahedron<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumeTetrahedronTrait<SimulationControl::kPolynomialOrder>>();
    }
    if constexpr (HasPyramid<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumePyramidTrait<SimulationControl::kPolynomialOrder>>();
    }
    if constexpr (HasHexahedron<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumeHexahedronTrait<SimulationControl::kPolynomialOrder>>();
    }
  }
}

template <typename SimulationControl, typename Callback>
inline void forEachAdjacencyElementType(Callback&& callback) {
  if constexpr (SimulationControl::kDimension == 1) {
    callback.template operator()<AdjacencyPointTrait<SimulationControl::kPolynomialOrder>>();
  } else if constexpr (SimulationControl::kDimension == 2) {
    callback.template operator()<AdjacencyLineTrait<SimulationControl::kPolynomialOrder>>();
  } else if constexpr (SimulationControl::kDimension == 3) {
    if constexpr (HasAdjacencyTriangle<SimulationControl::kMeshModel>) {
      callback.template operator()<AdjacencyTriangleTrait<SimulationControl::kPolynomialOrder>>();
    }
    if constexpr (HasAdjacencyQuadrangle<SimulationControl::kMeshModel>) {
      callback.template operator()<AdjacencyQuadrangleTrait<SimulationControl::kPolynomialOrder>>();
    }
  }
}

template <typename AdjacencyElementTrait, typename SimulationControl, typename Callback>
inline decltype(auto) dispatchAdjacencyParentVolumeElement([[maybe_unused]] const Isize parent_gmsh_type_number,
                                                           Callback&& callback) {
  if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Point) {
    return callback.template operator()<VolumeLineTrait<SimulationControl::kPolynomialOrder>>();
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line) {
    if constexpr (HasTriangle<SimulationControl::kMeshModel> && HasQuadrangle<SimulationControl::kMeshModel>) {
      if (parent_gmsh_type_number == VolumeTriangleTrait<SimulationControl::kPolynomialOrder>::kGmshTypeNumber) {
        return callback.template operator()<VolumeTriangleTrait<SimulationControl::kPolynomialOrder>>();
      }
      return callback.template operator()<VolumeQuadrangleTrait<SimulationControl::kPolynomialOrder>>();
    } else if constexpr (HasTriangle<SimulationControl::kMeshModel>) {
      return callback.template operator()<VolumeTriangleTrait<SimulationControl::kPolynomialOrder>>();
    } else if constexpr (HasQuadrangle<SimulationControl::kMeshModel>) {
      return callback.template operator()<VolumeQuadrangleTrait<SimulationControl::kPolynomialOrder>>();
    }
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Triangle) {
    if constexpr (HasTetrahedron<SimulationControl::kMeshModel> && HasPyramid<SimulationControl::kMeshModel>) {
      if (parent_gmsh_type_number == VolumeTetrahedronTrait<SimulationControl::kPolynomialOrder>::kGmshTypeNumber) {
        return callback.template operator()<VolumeTetrahedronTrait<SimulationControl::kPolynomialOrder>>();
      }
      return callback.template operator()<VolumePyramidTrait<SimulationControl::kPolynomialOrder>>();
    } else if constexpr (HasTetrahedron<SimulationControl::kMeshModel>) {
      return callback.template operator()<VolumeTetrahedronTrait<SimulationControl::kPolynomialOrder>>();
    }
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
    if constexpr (HasPyramid<SimulationControl::kMeshModel> && HasHexahedron<SimulationControl::kMeshModel>) {
      if (parent_gmsh_type_number == VolumePyramidTrait<SimulationControl::kPolynomialOrder>::kGmshTypeNumber) {
        return callback.template operator()<VolumePyramidTrait<SimulationControl::kPolynomialOrder>>();
      }
      return callback.template operator()<VolumeHexahedronTrait<SimulationControl::kPolynomialOrder>>();
    } else if constexpr (HasHexahedron<SimulationControl::kMeshModel>) {
      return callback.template operator()<VolumeHexahedronTrait<SimulationControl::kPolynomialOrder>>();
    }
  }
}

template <typename AdjacencyElementTrait, typename SimulationControl, typename Callback>
inline void forEachAdjacencyParentVolumeElement(Callback&& callback) {
  if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Point) {
    callback.template operator()<VolumeLineTrait<SimulationControl::kPolynomialOrder>>();
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line) {
    if constexpr (HasTriangle<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumeTriangleTrait<SimulationControl::kPolynomialOrder>>();
    }
    if constexpr (HasQuadrangle<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumeQuadrangleTrait<SimulationControl::kPolynomialOrder>>();
    }
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Triangle) {
    if constexpr (HasTetrahedron<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumeTetrahedronTrait<SimulationControl::kPolynomialOrder>>();
    }
    if constexpr (HasPyramid<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumePyramidTrait<SimulationControl::kPolynomialOrder>>();
    }
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
    if constexpr (HasPyramid<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumePyramidTrait<SimulationControl::kPolynomialOrder>>();
    }
    if constexpr (HasHexahedron<SimulationControl::kMeshModel>) {
      callback.template operator()<VolumeHexahedronTrait<SimulationControl::kPolynomialOrder>>();
    }
  }
}

template <typename VolumeElementTrait, typename SimulationControl,
          EquationModelEnum EquationModelType = SimulationControl::kEquationModel>
struct VolumeElementSolverBase;

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSolverBase<VolumeElementTrait, SimulationControl, EquationModelEnum::Euler> {
  Eigen::Array<
      Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>,
      Eigen::Dynamic, 1>
      variable_basis_function_coefficient_last_;
  Eigen::Array<
      Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>,
      Eigen::Dynamic, 1>
      variable_basis_function_coefficient_;

  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber,
                             VolumeElementTrait::kAllAdjacencyQuadratureNumber>,
               Eigen::Dynamic, 1>
      variable_adjacency_quadrature_;

  Eigen::Array<
      Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>,
      Eigen::Dynamic, 1>
      variable_residual_;

  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kDimension, VolumeElementTrait::kAllNodeNumber>, Eigen::Dynamic,
               1>
      variable_rotation_velocity_coefficient_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSolverBase<VolumeElementTrait, SimulationControl, EquationModelEnum::NS>
    : VolumeElementSolverBase<VolumeElementTrait, SimulationControl, EquationModelEnum::Euler> {
  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             VolumeElementTrait::kBasisFunctionNumber>,
               Eigen::Dynamic, 1>
      variable_gradient_basis_function_coefficient_;
};

template <typename VolumeElementTrait, typename SimulationControl,
          EquationModelEnum EquationModelType = SimulationControl::kEquationModel>
struct VolumeElementSolverDeviceBase;

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSolverDeviceBase<VolumeElementTrait, SimulationControl, EquationModelEnum::Euler> {
  Device::Array<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_last_;
  Device::Array<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_;

  Device::Array<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_adjacency_quadrature_;

  Device::Array<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_residual_;

  Device::Array<Real, SimulationControl::kDimension, VolumeElementTrait::kAllNodeNumber>
      variable_rotation_velocity_coefficient_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSolverDeviceBase<VolumeElementTrait, SimulationControl, EquationModelEnum::NS>
    : VolumeElementSolverDeviceBase<VolumeElementTrait, SimulationControl, EquationModelEnum::Euler> {
  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                VolumeElementTrait::kBasisFunctionNumber>
      variable_gradient_basis_function_coefficient_;
};

template <typename VolumeElementTrait, typename SimulationControl,
          ViscousFluxEnum ViscousFluxType = SimulationControl::kViscousFlux>
struct VolumeElementGradientSolver;

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementGradientSolver<VolumeElementTrait, SimulationControl, ViscousFluxEnum::None> {
  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             VolumeElementTrait::kBasisFunctionNumber>,
               Eigen::Dynamic, 1>
      variable_volume_gradient_basis_function_coefficient_;

  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             VolumeElementTrait::kBasisFunctionNumber>,
               Eigen::Dynamic, 1>
      variable_volume_gradient_residual_;
  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             VolumeElementTrait::kAllAdjacencyQuadratureNumber>,
               Eigen::Dynamic, 1>
      variable_volume_gradient_adjacency_quadrature_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementGradientSolver<VolumeElementTrait, SimulationControl, ViscousFluxEnum::BR1>
    : VolumeElementGradientSolver<VolumeElementTrait, SimulationControl, ViscousFluxEnum::None> {
  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             VolumeElementTrait::kBasisFunctionNumber>,
               Eigen::Dynamic, 1>
      variable_interface_gradient_basis_function_coefficient_;

  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             VolumeElementTrait::kAllAdjacencyQuadratureNumber>,
               Eigen::Dynamic, 1>
      variable_interface_gradient_adjacency_quadrature_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementGradientSolver<VolumeElementTrait, SimulationControl, ViscousFluxEnum::BR2>
    : VolumeElementGradientSolver<VolumeElementTrait, SimulationControl, ViscousFluxEnum::None> {
  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             VolumeElementTrait::kAllAdjacencyNodeNumber>,
               Eigen::Dynamic, 1>
      variable_interface_gradient_basis_function_coefficient_;

  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             VolumeElementTrait::kAllAdjacencyQuadratureNumber>,
               Eigen::Dynamic, 1>
      variable_interface_gradient_adjacency_quadrature_;
};

template <typename VolumeElementTrait, typename SimulationControl,
          ViscousFluxEnum ViscousFluxType = SimulationControl::kViscousFlux>
struct VolumeElementGradientSolverDevice;

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementGradientSolverDevice<VolumeElementTrait, SimulationControl, ViscousFluxEnum::None> {
  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_basis_function_coefficient_;

  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_residual_;
  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_volume_gradient_adjacency_quadrature_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementGradientSolverDevice<VolumeElementTrait, SimulationControl, ViscousFluxEnum::BR1>
    : VolumeElementGradientSolverDevice<VolumeElementTrait, SimulationControl, ViscousFluxEnum::None> {
  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                VolumeElementTrait::kBasisFunctionNumber>
      variable_interface_gradient_basis_function_coefficient_;

  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_interface_gradient_adjacency_quadrature_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementGradientSolverDevice<VolumeElementTrait, SimulationControl, ViscousFluxEnum::BR2>
    : VolumeElementGradientSolverDevice<VolumeElementTrait, SimulationControl, ViscousFluxEnum::None> {
  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                VolumeElementTrait::kAllAdjacencyNodeNumber>
      variable_interface_gradient_basis_function_coefficient_;

  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_interface_gradient_adjacency_quadrature_;
};

template <typename VolumeElementTrait, typename SimulationControl,
          SourceTermEnum SourceTermType = SimulationControl::kSourceTerm>
struct VolumeElementSourceSolver;

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSourceSolver<VolumeElementTrait, SimulationControl, SourceTermEnum::None> {};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSourceSolver<VolumeElementTrait, SimulationControl, SourceTermEnum::Boussinesq> {
  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kQuadratureNumber>,
               Eigen::Dynamic, 1>
      variable_source_quadrature_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSolverData
    : VolumeElementSolverBase<VolumeElementTrait, SimulationControl,
                              IsNS<SimulationControl::kEquationModel> ? EquationModelEnum::NS
                                                                      : EquationModelEnum::Euler>,
      VolumeElementGradientSolver<VolumeElementTrait, SimulationControl,
                                  IsNS<SimulationControl::kEquationModel> ? SimulationControl::kViscousFlux
                                                                          : ViscousFluxEnum::None>,
      VolumeElementSourceSolver<VolumeElementTrait, SimulationControl> {};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSolverDataDevice
    : VolumeElementSolverDeviceBase<VolumeElementTrait, SimulationControl,
                                    IsNS<SimulationControl::kEquationModel> ? EquationModelEnum::NS
                                                                            : EquationModelEnum::Euler>,
      VolumeElementGradientSolverDevice<VolumeElementTrait, SimulationControl,
                                        IsNS<SimulationControl::kEquationModel> ? SimulationControl::kViscousFlux
                                                                                : ViscousFluxEnum::None> {};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSolver : VolumeElementSolverData<VolumeElementTrait, SimulationControl> {
  Isize number_{0};

  Isize static_number_{0};
  Isize rotate_number_{0};

  inline void initializeVolumeElementSolver(const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh);

  inline void copyVolumeElementBasisFunctionCoefficient();

  inline void computeVolumeElementDeltaTime(const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
                                            /*const*/ Real courant_friedrichs_lewy_number, /*const*/ Real& delta_time);

  inline void rotateVolumeElementMesh(
      VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
      const Eigen::Vector<Real, SimulationControl::kDimension>& rotation_center,
      [[maybe_unused]] const Eigen::Vector<Real, 3>& rotation_axis, /*const*/ Real rotation_angular_velocity,
      const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& rotation_matrix);

  inline void computeVolumeElementQuadrature(const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
                                             [[maybe_unused]] const SourceTerm<SimulationControl>& source_term);

  inline void computeVolumeElementGradientQuadrature(const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh);

  template <bool IsSubtract, int ComponentCount>
  inline void addAdjacencyQuadratureProjection(
      const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
      const Eigen::Matrix<Real, ComponentCount, VolumeElementTrait::kAllAdjacencyQuadratureNumber>&
          adjacency_quadrature,
      Eigen::Matrix<Real, ComponentCount, VolumeElementTrait::kBasisFunctionNumber>& residual) const;

  inline void updateVolumeElementBasisFunctionCoefficient(
      const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
      const TimeIntegration<SimulationControl>& time_integration, /*const*/ int rk_step);

  inline void updateVolumeElementGradientBasisFunctionCoefficient(
      const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh);

  inline void computeVolumeElementMeanAbsoluteResidual(
      const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
      Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& residual);

  inline void readVolumeElementRawBinary(std::stringstream& raw_binary_ss);

  inline void writeVolumeElementRawBinary(std::stringstream& raw_binary_ss) const;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementSolverDevice : VolumeElementSolverDataDevice<VolumeElementTrait, SimulationControl> {
  Isize number_{0};

  Isize static_number_{0};
  Isize rotate_number_{0};

  inline void transferVolumeElementSolverToDevice(
      const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver);

  inline void copyVolumeElementBasisFunctionCoefficient();

  inline void rotateVolumeElementMesh(
      VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
      const Device::Vector<Real, SimulationControl::kDimension>& rotation_center,
      [[maybe_unused]] const Device::Vector<Real, 3>& rotation_axis, /*const*/ Real rotation_angular_velocity,
      const Device::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& rotation_matrix);

  inline void computeVolumeElementQuadrature(const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
                                             [[maybe_unused]] const SourceTermDevice<SimulationControl>& source_term);

  inline void computeVolumeElementGradientQuadrature(
      const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh);

  inline void updateVolumeElementBasisFunctionCoefficient(
      const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
      const TimeIntegration<SimulationControl>& time_integration, /*const*/ int rk_step);

  inline void updateVolumeElementBaseGradient(const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh);

  inline void updateVolumeElementBR1Gradient(const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh);

  inline void updateVolumeElementBR2Gradient(const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh);

  inline void updateVolumeElementGradientBasisFunctionCoefficient(
      const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh);

  inline void computeVolumeElementMeanAbsoluteResidual(
      const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
      Device::Vector<Real, SimulationControl::kConservedVariableNumber>& residual);

  inline void transferVolumeElementCoefficientToHost(
      VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver);
};

template <typename AdjacencyElementTrait, typename SimulationControl,
          EquationModelEnum EquationModelType =
              IsNS<SimulationControl::kEquationModel> ? EquationModelEnum::NS : EquationModelEnum::Euler>
struct AdjacencyElementSolverData;

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementSolverData<AdjacencyElementTrait, SimulationControl, EquationModelEnum::Euler> {
  Eigen::Array<
      Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>,
      Eigen::Dynamic, 1>
      interface_right_conserved_variable_;
  Eigen::Array<
      Eigen::Matrix<Real, SimulationControl::kComputationalVariableNumber, AdjacencyElementTrait::kQuadratureNumber>,
      Eigen::Dynamic, 1>
      boundary_dummy_right_computational_variable_;
};

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementSolverData<AdjacencyElementTrait, SimulationControl, EquationModelEnum::NS>
    : AdjacencyElementSolverData<AdjacencyElementTrait, SimulationControl, EquationModelEnum::Euler> {
  Eigen::Array<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                             AdjacencyElementTrait::kQuadratureNumber>,
               Eigen::Dynamic, 1>
      interface_right_conserved_variable_gradient_;
};

template <typename AdjacencyElementTrait, typename SimulationControl,
          EquationModelEnum EquationModelType =
              IsNS<SimulationControl::kEquationModel> ? EquationModelEnum::NS : EquationModelEnum::Euler>
struct AdjacencyElementSolverDataDevice;

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementSolverDataDevice<AdjacencyElementTrait, SimulationControl, EquationModelEnum::Euler> {
  Device::Array<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
      interface_right_conserved_variable_;
  Device::Array<Real, SimulationControl::kComputationalVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
      boundary_dummy_right_computational_variable_;
};

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementSolverDataDevice<AdjacencyElementTrait, SimulationControl, EquationModelEnum::NS>
    : AdjacencyElementSolverDataDevice<AdjacencyElementTrait, SimulationControl, EquationModelEnum::Euler> {
  Device::Array<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                AdjacencyElementTrait::kQuadratureNumber>
      interface_right_conserved_variable_gradient_;
};

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementSolver : AdjacencyElementSolverData<AdjacencyElementTrait, SimulationControl> {
  Isize number_{0};

  Isize interior_number_{0};
  Isize boundary_number_{0};
  Isize interface_number_{0};

  Isize static_number_{0};
  Isize interior_static_number_{0};
  Isize boundary_static_number_{0};

  Isize rotate_number_{0};
  Isize interior_rotate_number_{0};
  Isize boundary_rotate_number_{0};

  inline void initializeAdjacencyElementSolver(
      const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh);

  inline void updateAdjacencyElementBoundaryVariable(
      const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh, /*const*/ Real time);

  inline void updateAdjacencyElementInterfaceVariable(Mesh<SimulationControl>& mesh,
                                                      const Solver<SimulationControl>& solver);

  inline void updateAdjacencyElementInterfaceVariableGradient(const Mesh<SimulationControl>& mesh,
                                                              const Solver<SimulationControl>& solver);

  inline void rotateAdjacencyElementMesh(
      AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh,
      const Eigen::Vector<Real, SimulationControl::kDimension>& rotation_center,
      const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& rotation_matrix);

  [[nodiscard]] inline Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>>
  getVariableAdjacencyQuadrature(Solver<SimulationControl>& solver, const AdjacencyParent& parent,
                                 /*const*/ Isize quadrature_node_sequence_in_parent);

  inline void computeInteriorAdjacencyElementQuadrature(const Mesh<SimulationControl>& mesh,
                                                        Solver<SimulationControl>& solver);

  inline void computeBoundaryAdjacencyElementQuadrature(const Mesh<SimulationControl>& mesh,
                                                        Solver<SimulationControl>& solver);

  inline void computeInterfaceAdjacencyElementQuadrature(const Mesh<SimulationControl>& mesh,
                                                         Solver<SimulationControl>& solver);

  [[nodiscard]] inline Eigen::Ref<
      Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
  getVariableVolumeGradientAdjacencyQuadrature(Solver<SimulationControl>& solver, const AdjacencyParent& parent,
                                               /*const*/ Isize quadrature_node_sequence_in_parent);

  [[nodiscard]] inline Eigen::Ref<
      Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
  getVariableInterfaceGradientAdjacencyQuadrature(Solver<SimulationControl>& solver, const AdjacencyParent& parent,
                                                  /*const*/ Isize quadrature_node_sequence_in_parent);

  inline void computeInteriorAdjacencyElementGradientQuadrature(const Mesh<SimulationControl>& mesh,
                                                                Solver<SimulationControl>& solver);

  inline void computeBoundaryAdjacencyElementGradientQuadrature(const Mesh<SimulationControl>& mesh,
                                                                Solver<SimulationControl>& solver);

  inline void computeInterfaceAdjacencyElementGradientQuadrature(const Mesh<SimulationControl>& mesh,
                                                                 Solver<SimulationControl>& solver);
};

template <int Tag>
struct EmptyParentVolumeViewDevice {};

template <typename VolumeElementTrait, typename SimulationControl,
          ViscousFluxEnum ViscousFluxType =
              IsNS<SimulationControl::kEquationModel> ? SimulationControl::kViscousFlux : ViscousFluxEnum::None>
struct AdjacencyParentGradientViewDevice {};

template <typename VolumeElementTrait, typename SimulationControl>
struct AdjacencyParentGradientViewDevice<VolumeElementTrait, SimulationControl, ViscousFluxEnum::BR1> {
  Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                    VolumeElementTrait::kBasisFunctionNumber>
      variable_gradient_basis_function_coefficient_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct AdjacencyParentGradientViewDevice<VolumeElementTrait, SimulationControl, ViscousFluxEnum::BR2> {
  Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                    VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_basis_function_coefficient_;
  Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                    VolumeElementTrait::kAllAdjacencyNodeNumber>
      variable_interface_gradient_basis_function_coefficient_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct AdjacencyInterfaceParentViewDevice : AdjacencyParentGradientViewDevice<VolumeElementTrait, SimulationControl> {
  Isize number_{0};
  Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_;

  [[nodiscard]] static AdjacencyInterfaceParentViewDevice make(const SolverDevice<SimulationControl>& solver) {
    const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
        solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    AdjacencyInterfaceParentViewDevice view;
    view.number_ = volume_element_solver.number_;
    view.variable_basis_function_coefficient_ = volume_element_solver.variable_basis_function_coefficient_.view();
    if constexpr (IsNS<SimulationControl::kEquationModel>) {
      if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
        view.variable_gradient_basis_function_coefficient_ =
            volume_element_solver.variable_gradient_basis_function_coefficient_.view();
      } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
        view.variable_volume_gradient_basis_function_coefficient_ =
            volume_element_solver.variable_volume_gradient_basis_function_coefficient_.view();
        view.variable_interface_gradient_basis_function_coefficient_ =
            volume_element_solver.variable_interface_gradient_basis_function_coefficient_.view();
      }
    }
    return view;
  }
};

template <typename VolumeElementTrait, typename SimulationControl,
          bool HasInterfaceGradient =
              IsNS<SimulationControl::kEquationModel> && (SimulationControl::kViscousFlux != ViscousFluxEnum::None)>
struct AdjacencyFluxParentGradientViewDevice {};

template <typename VolumeElementTrait, typename SimulationControl>
struct AdjacencyFluxParentGradientViewDevice<VolumeElementTrait, SimulationControl, true> {
  Device::ArrayView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                    VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_interface_gradient_adjacency_quadrature_;
};

template <typename VolumeElementTrait, typename SimulationControl>
struct AdjacencyFluxParentViewDevice : AdjacencyInterfaceParentViewDevice<VolumeElementTrait, SimulationControl>,
                                       AdjacencyFluxParentGradientViewDevice<VolumeElementTrait, SimulationControl> {
  Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
      nodal_adjacency_basis_function_;
  Device::ArrayView<const Real, SimulationControl::kDimension, VolumeElementTrait::kAllNodeNumber>
      variable_rotation_velocity_coefficient_;
  Device::ArrayView<Real, SimulationControl::kConservedVariableNumber,
                    VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_adjacency_quadrature_;
  Device::ArrayView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                    VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_volume_gradient_adjacency_quadrature_;

  [[nodiscard]] static AdjacencyFluxParentViewDevice make(const MeshDevice<SimulationControl>& mesh,
                                                          SolverDevice<SimulationControl>& solver) {
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
        mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
        solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    AdjacencyFluxParentViewDevice view;
    static_cast<AdjacencyInterfaceParentViewDevice<VolumeElementTrait, SimulationControl>&>(view) =
        AdjacencyInterfaceParentViewDevice<VolumeElementTrait, SimulationControl>::make(solver);
    view.nodal_adjacency_basis_function_ = volume_element_mesh.nodal_adjacency_basis_function_.view();
    view.variable_rotation_velocity_coefficient_ = volume_element_solver.variable_rotation_velocity_coefficient_.view();
    view.variable_adjacency_quadrature_ = volume_element_solver.variable_adjacency_quadrature_.view();
    view.variable_volume_gradient_adjacency_quadrature_ =
        volume_element_solver.variable_volume_gradient_adjacency_quadrature_.view();
    if constexpr (IsNS<SimulationControl::kEquationModel> && SimulationControl::kViscousFlux != ViscousFluxEnum::None) {
      view.variable_interface_gradient_adjacency_quadrature_ =
          volume_element_solver.variable_interface_gradient_adjacency_quadrature_.view();
    }
    return view;
  }
};

template <typename AdjacencyElementTrait, typename SimulationControl, template <typename, typename> typename ParentView>
struct AdjacencyParentPackDataDevice;

template <int PolynomialOrder, typename SimulationControl, template <typename, typename> typename ParentView>
struct AdjacencyParentPackDataDevice<AdjacencyPointTrait<PolynomialOrder>, SimulationControl, ParentView> {
  using LineTrait = VolumeLineTrait<PolynomialOrder>;

  ParentView<LineTrait, SimulationControl> line_;

  template <typename VolumeElementTrait>
  [[nodiscard]] constexpr ParentView<VolumeElementTrait, SimulationControl>& get() {
    if constexpr (VolumeElementTrait::kElementType == ElementEnum::Line) {
      return this->line_;
    }
  }

  template <typename VolumeElementTrait>
  [[nodiscard]] constexpr const ParentView<VolumeElementTrait, SimulationControl>& get() const {
    if constexpr (VolumeElementTrait::kElementType == ElementEnum::Line) {
      return this->line_;
    }
  }
};

template <int PolynomialOrder, typename SimulationControl, template <typename, typename> typename ParentView>
struct AdjacencyParentPackDataDevice<AdjacencyLineTrait<PolynomialOrder>, SimulationControl, ParentView> {
  using TriangleTrait = VolumeTriangleTrait<PolynomialOrder>;
  using QuadrangleTrait = VolumeQuadrangleTrait<PolynomialOrder>;

  [[no_unique_address]] std::conditional_t<HasTriangle<SimulationControl::kMeshModel>,
                                           ParentView<TriangleTrait, SimulationControl>, EmptyParentVolumeViewDevice<0>>
      triangle_;
  [[no_unique_address]] std::conditional_t<HasQuadrangle<SimulationControl::kMeshModel>,
                                           ParentView<QuadrangleTrait, SimulationControl>,
                                           EmptyParentVolumeViewDevice<1>> quadrangle_;

  template <typename VolumeElementTrait>
  [[nodiscard]] constexpr ParentView<VolumeElementTrait, SimulationControl>& get() {
    if constexpr (HasTriangle<SimulationControl::kMeshModel> &&
                  VolumeElementTrait::kElementType == ElementEnum::Triangle) {
      return this->triangle_;
    } else if constexpr (HasQuadrangle<SimulationControl::kMeshModel> &&
                         VolumeElementTrait::kElementType == ElementEnum::Quadrangle) {
      return this->quadrangle_;
    }
  }

  template <typename VolumeElementTrait>
  [[nodiscard]] constexpr const ParentView<VolumeElementTrait, SimulationControl>& get() const {
    if constexpr (HasTriangle<SimulationControl::kMeshModel> &&
                  VolumeElementTrait::kElementType == ElementEnum::Triangle) {
      return this->triangle_;
    } else if constexpr (HasQuadrangle<SimulationControl::kMeshModel> &&
                         VolumeElementTrait::kElementType == ElementEnum::Quadrangle) {
      return this->quadrangle_;
    }
  }
};

template <int PolynomialOrder, typename SimulationControl, template <typename, typename> typename ParentView>
struct AdjacencyParentPackDataDevice<AdjacencyTriangleTrait<PolynomialOrder>, SimulationControl, ParentView> {
  using TetrahedronTrait = VolumeTetrahedronTrait<PolynomialOrder>;
  using PyramidTrait = VolumePyramidTrait<PolynomialOrder>;

  [[no_unique_address]] std::conditional_t<HasTetrahedron<SimulationControl::kMeshModel>,
                                           ParentView<TetrahedronTrait, SimulationControl>,
                                           EmptyParentVolumeViewDevice<0>> tetrahedron_;
  [[no_unique_address]] std::conditional_t<HasPyramid<SimulationControl::kMeshModel>,
                                           ParentView<PyramidTrait, SimulationControl>, EmptyParentVolumeViewDevice<1>>
      pyramid_;

  template <typename VolumeElementTrait>
  [[nodiscard]] constexpr ParentView<VolumeElementTrait, SimulationControl>& get() {
    if constexpr (HasTetrahedron<SimulationControl::kMeshModel> &&
                  VolumeElementTrait::kElementType == ElementEnum::Tetrahedron) {
      return this->tetrahedron_;
    } else if constexpr (HasPyramid<SimulationControl::kMeshModel> &&
                         VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
      return this->pyramid_;
    }
  }

  template <typename VolumeElementTrait>
  [[nodiscard]] constexpr const ParentView<VolumeElementTrait, SimulationControl>& get() const {
    if constexpr (HasTetrahedron<SimulationControl::kMeshModel> &&
                  VolumeElementTrait::kElementType == ElementEnum::Tetrahedron) {
      return this->tetrahedron_;
    } else if constexpr (HasPyramid<SimulationControl::kMeshModel> &&
                         VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
      return this->pyramid_;
    }
  }
};

template <int PolynomialOrder, typename SimulationControl, template <typename, typename> typename ParentView>
struct AdjacencyParentPackDataDevice<AdjacencyQuadrangleTrait<PolynomialOrder>, SimulationControl, ParentView> {
  using PyramidTrait = VolumePyramidTrait<PolynomialOrder>;
  using HexahedronTrait = VolumeHexahedronTrait<PolynomialOrder>;

  [[no_unique_address]] std::conditional_t<HasPyramid<SimulationControl::kMeshModel>,
                                           ParentView<PyramidTrait, SimulationControl>, EmptyParentVolumeViewDevice<0>>
      pyramid_;
  [[no_unique_address]] std::conditional_t<HasHexahedron<SimulationControl::kMeshModel>,
                                           ParentView<HexahedronTrait, SimulationControl>,
                                           EmptyParentVolumeViewDevice<1>> hexahedron_;

  template <typename VolumeElementTrait>
  [[nodiscard]] constexpr ParentView<VolumeElementTrait, SimulationControl>& get() {
    if constexpr (HasPyramid<SimulationControl::kMeshModel> &&
                  VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
      return this->pyramid_;
    } else if constexpr (HasHexahedron<SimulationControl::kMeshModel> &&
                         VolumeElementTrait::kElementType == ElementEnum::Hexahedron) {
      return this->hexahedron_;
    }
  }

  template <typename VolumeElementTrait>
  [[nodiscard]] constexpr const ParentView<VolumeElementTrait, SimulationControl>& get() const {
    if constexpr (HasPyramid<SimulationControl::kMeshModel> &&
                  VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
      return this->pyramid_;
    } else if constexpr (HasHexahedron<SimulationControl::kMeshModel> &&
                         VolumeElementTrait::kElementType == ElementEnum::Hexahedron) {
      return this->hexahedron_;
    }
  }
};

template <typename AdjacencyElementTrait, typename SimulationControl, template <typename, typename> typename ParentView>
struct AdjacencyParentPackDevice : AdjacencyParentPackDataDevice<AdjacencyElementTrait, SimulationControl, ParentView> {
  template <typename Callback>
  constexpr decltype(auto) dispatch(const Isize parent_gmsh_type, Callback&& callback) const {
    return dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
        parent_gmsh_type, [&]<typename VolumeElementTrait>() -> decltype(auto) {
          return callback.template operator()<VolumeElementTrait>(this->template get<VolumeElementTrait>());
        });
  }

  template <typename... Args>
  void fill(Args&&... args) {
    forEachAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
        [&]<typename VolumeElementTrait>() -> void {
          this->template get<VolumeElementTrait>() =
              ParentView<VolumeElementTrait, SimulationControl>::make(std::forward<Args>(args)...);
        });
  }

  template <typename... Args>
  [[nodiscard]] static AdjacencyParentPackDevice make(Args&&... args) {
    AdjacencyParentPackDevice pack;
    pack.fill(std::forward<Args>(args)...);
    return pack;
  }
};

template <typename AdjacencyElementTrait, typename SimulationControl>
using AdjacencyInterfaceParentPackDevice =
    AdjacencyParentPackDevice<AdjacencyElementTrait, SimulationControl, AdjacencyInterfaceParentViewDevice>;

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyFluxParentPackDevice
    : AdjacencyParentPackDevice<AdjacencyElementTrait, SimulationControl, AdjacencyFluxParentViewDevice> {
  [[nodiscard]] static AdjacencyFluxParentPackDevice make(const MeshDevice<SimulationControl>& mesh,
                                                          SolverDevice<SimulationControl>& solver) {
    AdjacencyFluxParentPackDevice pack;
    pack.fill(mesh, solver);
    return pack;
  }

  [[nodiscard]] Device::VectorView<Real, SimulationControl::kConservedVariableNumber> getVariableAdjacencyQuadrature(
      const AdjacencyParent& parent, const Isize quadrature_node_sequence_in_parent) const {
    return this->dispatch(parent.gmsh_type_,
                          [&]<typename VolumeElementTrait>(
                              const AdjacencyFluxParentViewDevice<VolumeElementTrait, SimulationControl>& parent_view)
                              -> Device::VectorView<Real, SimulationControl::kConservedVariableNumber> {
                            return parent_view.variable_adjacency_quadrature_.slice(
                                parent.index_, parent_view.number_,
                                Device::Slice<SimulationControl::kConservedVariableNumber>::all(),
                                Device::Slice<1>::seqN(quadrature_node_sequence_in_parent));
                          });
  }

  [[nodiscard]] Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
  getVariableVolumeGradientAdjacencyQuadrature(const AdjacencyParent& parent,
                                               const Isize quadrature_node_sequence_in_parent) const {
    return this->dispatch(
        parent.gmsh_type_,
        [&]<typename VolumeElementTrait>(
            const AdjacencyFluxParentViewDevice<VolumeElementTrait, SimulationControl>& parent_view)
            -> Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension> {
          return parent_view.variable_volume_gradient_adjacency_quadrature_.slice(
              parent.index_, parent_view.number_,
              Device::Slice<SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>::all(),
              Device::Slice<1>::seqN(quadrature_node_sequence_in_parent));
        });
  }

  [[nodiscard]] Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
  getVariableInterfaceGradientAdjacencyQuadrature(const AdjacencyParent& parent,
                                                  const Isize quadrature_node_sequence_in_parent) const {
    return this->dispatch(
        parent.gmsh_type_,
        [&]<typename VolumeElementTrait>(
            const AdjacencyFluxParentViewDevice<VolumeElementTrait, SimulationControl>& parent_view)
            -> Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension> {
          return parent_view.variable_interface_gradient_adjacency_quadrature_.slice(
              parent.index_, parent_view.number_,
              Device::Slice<SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>::all(),
              Device::Slice<1>::seqN(quadrature_node_sequence_in_parent));
        });
  }
};

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementSolverDevice : AdjacencyElementSolverDataDevice<AdjacencyElementTrait, SimulationControl> {
  Isize number_{0};

  Isize interior_number_{0};
  Isize boundary_number_{0};
  Isize interface_number_{0};

  Isize static_number_{0};
  Isize interior_static_number_{0};
  Isize boundary_static_number_{0};

  Isize rotate_number_{0};
  Isize interior_rotate_number_{0};
  Isize boundary_rotate_number_{0};

  inline void transferAdjacencyElementSolverToDevice(
      const AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>& adjacency_element_solver);

  inline void updateAdjacencyElementBoundaryVariable(
      const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh, /*const*/ Real time);

  inline void updateAdjacencyElementInterfaceVariable(MeshDevice<SimulationControl>& mesh,
                                                      const SolverDevice<SimulationControl>& solver);

  inline void updateAdjacencyElementInterfaceVariableGradient(const MeshDevice<SimulationControl>& mesh,
                                                              const SolverDevice<SimulationControl>& solver);

  inline void rotateAdjacencyElementMesh(
      AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh,
      const Device::Vector<Real, SimulationControl::kDimension>& rotation_center,
      const Device::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& rotation_matrix);

  inline void computeInteriorAdjacencyElementQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                        SolverDevice<SimulationControl>& solver);

  inline void computeBoundaryAdjacencyElementQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                        SolverDevice<SimulationControl>& solver);

  inline void computeInterfaceAdjacencyElementQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                         SolverDevice<SimulationControl>& solver);

  inline void computeInteriorAdjacencyElementGradientQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                                SolverDevice<SimulationControl>& solver);

  inline void computeBoundaryAdjacencyElementGradientQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                                SolverDevice<SimulationControl>& solver);

  inline void computeInterfaceAdjacencyElementGradientQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                                 SolverDevice<SimulationControl>& solver);
};

template <typename SimulationControl>
struct SolverBase {
#ifdef SUBROSA_DG_DEVELOP
  const int error_output_interval_{1};
#else
  const int error_output_interval_{10};
#endif
  std::filesystem::path raw_binary_path_;
  std::stringstream raw_binary_ss_;
  std::fstream error_finout_;
  std::future<void> write_raw_binary_future_;

  Eigen::Vector<Real, SimulationControl::kDimension> rotation_center_;
  Eigen::Vector<Real, 3> rotation_axis_{0.0_r, 0.0_r, 1.0_r};
  Real rotation_angular_velocity_{0.0_r};
  Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension> rotation_matrix_;

  Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> residual_;
};

template <typename SimulationControl>
struct SolverDeviceBase {
  Device::Vector<Real, SimulationControl::kDimension> rotation_center_;
  Device::Vector<Real, 3> rotation_axis_;
  Real rotation_angular_velocity_{0.0};
  Device::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension> rotation_matrix_;

  Device::Vector<Real, SimulationControl::kConservedVariableNumber> residual_;
};

template <typename SimulationControl, int Dimension = SimulationControl::kDimension>
struct SolverData;

template <typename SimulationControl>
struct SolverData<SimulationControl, 1> : SolverBase<SimulationControl> {
  VolumeElementSolver<VolumeLineTrait<SimulationControl::kPolynomialOrder>, SimulationControl> line_;
  AdjacencyElementSolver<AdjacencyPointTrait<SimulationControl::kPolynomialOrder>, SimulationControl> point_;
};

template <typename SimulationControl>
struct SolverData<SimulationControl, 2> : SolverBase<SimulationControl> {
  VolumeElementSolver<VolumeTriangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> triangle_;
  VolumeElementSolver<VolumeQuadrangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> quadrangle_;
  AdjacencyElementSolver<AdjacencyLineTrait<SimulationControl::kPolynomialOrder>, SimulationControl> line_;
};

template <typename SimulationControl>
struct SolverData<SimulationControl, 3> : SolverBase<SimulationControl> {
  VolumeElementSolver<VolumeTetrahedronTrait<SimulationControl::kPolynomialOrder>, SimulationControl> tetrahedron_;
  VolumeElementSolver<VolumePyramidTrait<SimulationControl::kPolynomialOrder>, SimulationControl> pyramid_;
  VolumeElementSolver<VolumeHexahedronTrait<SimulationControl::kPolynomialOrder>, SimulationControl> hexahedron_;
  AdjacencyElementSolver<AdjacencyTriangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> triangle_;
  AdjacencyElementSolver<AdjacencyQuadrangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> quadrangle_;
};

template <typename SimulationControl, int Dimension = SimulationControl::kDimension>
struct SolverDataDevice;

template <typename SimulationControl>
struct SolverDataDevice<SimulationControl, 1> : SolverDeviceBase<SimulationControl> {
  VolumeElementSolverDevice<VolumeLineTrait<SimulationControl::kPolynomialOrder>, SimulationControl> line_;
  AdjacencyElementSolverDevice<AdjacencyPointTrait<SimulationControl::kPolynomialOrder>, SimulationControl> point_;
};

template <typename SimulationControl>
struct SolverDataDevice<SimulationControl, 2> : SolverDeviceBase<SimulationControl> {
  VolumeElementSolverDevice<VolumeTriangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> triangle_;
  VolumeElementSolverDevice<VolumeQuadrangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl> quadrangle_;
  AdjacencyElementSolverDevice<AdjacencyLineTrait<SimulationControl::kPolynomialOrder>, SimulationControl> line_;
};

template <typename SimulationControl>
struct SolverDataDevice<SimulationControl, 3> : SolverDeviceBase<SimulationControl> {
  VolumeElementSolverDevice<VolumeTetrahedronTrait<SimulationControl::kPolynomialOrder>, SimulationControl>
      tetrahedron_;
  VolumeElementSolverDevice<VolumePyramidTrait<SimulationControl::kPolynomialOrder>, SimulationControl> pyramid_;
  VolumeElementSolverDevice<VolumeHexahedronTrait<SimulationControl::kPolynomialOrder>, SimulationControl> hexahedron_;
  AdjacencyElementSolverDevice<AdjacencyTriangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl>
      triangle_;
  AdjacencyElementSolverDevice<AdjacencyQuadrangleTrait<SimulationControl::kPolynomialOrder>, SimulationControl>
      quadrangle_;
};

template <typename SimulationControl>
struct Solver : SolverData<SimulationControl> {
  template <typename VolumeElementTrait>
  static VolumeElementSolver<VolumeElementTrait, SimulationControl> Solver::* getVolumeElement() {
    if constexpr (SimulationControl::kDimension == 1) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Line) {
        return &Solver<SimulationControl>::line_;
      }
    } else if constexpr (SimulationControl::kDimension == 2) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Triangle) {
        return &Solver<SimulationControl>::triangle_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Quadrangle) {
        return &Solver<SimulationControl>::quadrangle_;
      }
    } else if constexpr (SimulationControl::kDimension == 3) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Tetrahedron) {
        return &Solver<SimulationControl>::tetrahedron_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
        return &Solver<SimulationControl>::pyramid_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Hexahedron) {
        return &Solver<SimulationControl>::hexahedron_;
      }
    }
    return nullptr;
  }

  template <typename AdjacencyElementTrait>
  static AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl> Solver::* getAdjacencyElement() {
    if constexpr (SimulationControl::kDimension == 1) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Point) {
        return &Solver<SimulationControl>::point_;
      }
    } else if constexpr (SimulationControl::kDimension == 2) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line) {
        return &Solver<SimulationControl>::line_;
      }
    } else if constexpr (SimulationControl::kDimension == 3) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Triangle) {
        return &Solver<SimulationControl>::triangle_;
      } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
        return &Solver<SimulationControl>::quadrangle_;
      }
    }
    return nullptr;
  }

  inline void initializeSolver(const Mesh<SimulationControl>& mesh);

  inline void initializeBasisFunctionCoefficient(const Mesh<SimulationControl>& mesh);

  inline void updateBoundaryVariable(const Mesh<SimulationControl>& mesh, /*const*/ Real time);

  inline void updateInterfaceVariable(Mesh<SimulationControl>& mesh);

  inline void updateInterfaceVariableGradient(const Mesh<SimulationControl>& mesh);

  inline void copyBasisFunctionCoefficient();

  inline void rotateMesh(Mesh<SimulationControl>& mesh, /*const*/ Real time);

  inline void computeVolumeQuadrature(const Mesh<SimulationControl>& mesh,
                                      const SourceTerm<SimulationControl>& source_term);

  inline void computeVolumeGradientQuadrature(const Mesh<SimulationControl>& mesh);

  inline void computeAdjacencyQuadrature(const Mesh<SimulationControl>& mesh);

  inline void computeAdjacencyGradientQuadrature(const Mesh<SimulationControl>& mesh);

  inline void updateBasisFunctionCoefficient(const Mesh<SimulationControl>& mesh,
                                             const TimeIntegration<SimulationControl>& time_integration,
                                             /*const*/ int rk_step);

  inline void updateGradientBasisFunctionCoefficient(const Mesh<SimulationControl>& mesh);

  inline void stepSolver(Mesh<SimulationControl>& mesh, const SourceTerm<SimulationControl>& source_term,
                         const TimeIntegration<SimulationControl>& time_integration);

  inline void stepView(Mesh<SimulationControl>& mesh, ViewSolver<SimulationControl>& view_solver,
                       const std::filesystem::path& raw_binary_path);

  inline void computeMeanAbsoluteResidual(const Mesh<SimulationControl>& mesh);

  inline void readRawBinary(const std::filesystem::path& raw_binary_path, Real& time);

  inline void writeRawBinary(const std::filesystem::path& raw_binary_path, /*const*/ Real time,
                             /*const*/ Real delta_time);
};

template <typename SimulationControl>
struct SolverDevice : SolverDataDevice<SimulationControl> {
  template <typename VolumeElementTrait>
  static VolumeElementSolverDevice<VolumeElementTrait, SimulationControl> SolverDevice::* getVolumeElement() {
    if constexpr (SimulationControl::kDimension == 1) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Line) {
        return &SolverDevice<SimulationControl>::line_;
      }
    } else if constexpr (SimulationControl::kDimension == 2) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Triangle) {
        return &SolverDevice<SimulationControl>::triangle_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Quadrangle) {
        return &SolverDevice<SimulationControl>::quadrangle_;
      }
    } else if constexpr (SimulationControl::kDimension == 3) {
      if constexpr (VolumeElementTrait::kElementType == ElementEnum::Tetrahedron) {
        return &SolverDevice<SimulationControl>::tetrahedron_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
        return &SolverDevice<SimulationControl>::pyramid_;
      } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Hexahedron) {
        return &SolverDevice<SimulationControl>::hexahedron_;
      }
    }
    return nullptr;
  }

  template <typename AdjacencyElementTrait>
  static AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl> SolverDevice::* getAdjacencyElement() {
    if constexpr (SimulationControl::kDimension == 1) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Point) {
        return &SolverDevice<SimulationControl>::point_;
      }
    } else if constexpr (SimulationControl::kDimension == 2) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line) {
        return &SolverDevice<SimulationControl>::line_;
      }
    } else if constexpr (SimulationControl::kDimension == 3) {
      if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Triangle) {
        return &SolverDevice<SimulationControl>::triangle_;
      } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
        return &SolverDevice<SimulationControl>::quadrangle_;
      }
    }
    return nullptr;
  }

  inline void transferSolverToDevice(const Solver<SimulationControl>& solver);

  inline void updateBoundaryVariable(const MeshDevice<SimulationControl>& mesh, /*const*/ Real time);

  inline void updateInterfaceVariable(MeshDevice<SimulationControl>& mesh);

  inline void updateInterfaceVariableGradient(const MeshDevice<SimulationControl>& mesh);

  inline void copyBasisFunctionCoefficient();

  inline void rotateMesh(MeshDevice<SimulationControl>& mesh, /*const*/ Real time);

  inline void computeVolumeQuadrature(const MeshDevice<SimulationControl>& mesh,
                                      [[maybe_unused]] const SourceTermDevice<SimulationControl>& source_term);

  inline void computeVolumeGradientQuadrature(const MeshDevice<SimulationControl>& mesh);

  inline void computeAdjacencyQuadrature(const MeshDevice<SimulationControl>& mesh);

  inline void computeAdjacencyGradientQuadrature(const MeshDevice<SimulationControl>& mesh);

  inline void updateBasisFunctionCoefficient(const MeshDevice<SimulationControl>& mesh,
                                             const TimeIntegration<SimulationControl>& time_integration,
                                             /*const*/ int rk_step);

  inline void updateGradientBasisFunctionCoefficient(const MeshDevice<SimulationControl>& mesh);

  inline void stepSolver(MeshDevice<SimulationControl>& mesh, const SourceTermDevice<SimulationControl>& source_term,
                         const TimeIntegration<SimulationControl>& time_integration);

  inline void computeMeanAbsoluteResidual(const MeshDevice<SimulationControl>& mesh, Solver<SimulationControl>& solver);

  inline void transferCoefficientToHost(Solver<SimulationControl>& solver);
};

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_SOLVE_CONTROL_CPP_
