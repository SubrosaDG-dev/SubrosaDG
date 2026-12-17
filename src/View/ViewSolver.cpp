/**
 * @file ViewSolver.cpp
 * @brief Implementation of the ViewSolver class for handling view-related computations.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2026-11-23
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_VIEW_SOLVER_CPP_
#define SUBROSA_DG_VIEW_SOLVER_CPP_

#include <oneapi/tbb.h>

#include <Eigen/Core>
#include <Eigen/Eigenvalues>
#include <cmath>
#include <filesystem>

#include "Solver/SolveControl.cpp"
#include "Solver/VariableConvertor.cpp"
#include "Solver/ViscousFlux.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Concept.cpp"
#include "Utils/Enum.cpp"
#include "View/IOControl.cpp"

namespace SubrosaDG {

template <typename ElementTrait, typename SimulationControl>
struct ViewVariable {
  Eigen::Matrix<Real, SimulationControl::kComputationalVariableNumber, ElementTrait::kAllNodeNumber> computational_;
  Eigen::Matrix<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension,
                ElementTrait::kAllNodeNumber>
      primitive_gradient_;

  void convertComputationalFromConserved(const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber,
                                                             ElementTrait::kAllNodeNumber>& all_conserved_variable) {
    for (Isize i = 0; i < ElementTrait::kAllNodeNumber; i++) {
      const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& conserved_variable =
          all_conserved_variable.col(i);
      Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber> computational_variable;
      Variable<SimulationControl>::convertComputationalFromConserved(conserved_variable, computational_variable);
      this->computational_.col(i) = computational_variable;
    }
  }

  void convertPrimitiveGradientFromConservedGradient(
      const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          ElementTrait::kAllNodeNumber>& all_conserved_variable_gradient) {
    for (Isize i = 0; i < ElementTrait::kAllNodeNumber; i++) {
      const Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable =
          this->computational_.col(i);
      const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>&
          conserved_variable_gradient = all_conserved_variable_gradient.col(i);
      Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
          primitive_variable_gradient;
      VariableGradient<SimulationControl>::convertPrimitiveFromConserved(
          computational_variable, conserved_variable_gradient, primitive_variable_gradient);
      this->primitive_gradient_.col(i) = primitive_variable_gradient;
    }
  }

  [[nodiscard]] Real get(const ViewVariableEnum variable_type, const Isize column) const {
    const Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable =
        this->computational_.col(column);
    const Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>&
        primitive_variable_gradient = this->primitive_gradient_.col(column);
    switch (variable_type) {
    case ViewVariableEnum::Density:
      return Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable);
    case ViewVariableEnum::Velocity:
      return Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
                 computational_variable)
          .norm();
    case ViewVariableEnum::Temperature:
      return PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
          Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
              computational_variable));
    case ViewVariableEnum::Pressure:
      return Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
          computational_variable);
    case ViewVariableEnum::SoundSpeed:
      return PhysicalModel<SimulationControl, PhysicalModelData>::computeSoundSpeedFromDensityPressure(
          Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable),
          Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(computational_variable));
    case ViewVariableEnum::MachNumber:
      return Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
                 computational_variable)
                 .norm() /
             PhysicalModel<SimulationControl, PhysicalModelData>::computeSoundSpeedFromDensityPressure(
                 Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
                     computational_variable),
                 Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
                     computational_variable));
    case ViewVariableEnum::Entropy:
      if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
        return PhysicalModel<SimulationControl, PhysicalModelData>::computeEntropyFromDensityPressure(
            Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable),
            Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
                computational_variable));
      } else {
        return 0.0_r;
      }
    case ViewVariableEnum::Vorticity:
      if constexpr (SimulationControl::kDimension == 2) {
        // vorticity = dv/dx - du/dy
        return VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityY,
                                                                       VariableGradientEnum::X>(
                   primitive_variable_gradient) -
               VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityX,
                                                                       VariableGradientEnum::Y>(
                   primitive_variable_gradient);
      } else if constexpr (SimulationControl::kDimension == 3) {
        // vorticity = sqrt( (dw/dy - dv/dz)^2 + (du/dz - dw/dx)^2 + (dv/dx - du/dy)^2 )
        const Real partial_velocity_z_over_partial_y_minus_partial_velocity_y_over_partial_z =
            VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityZ,
                                                                    VariableGradientEnum::Y>(
                primitive_variable_gradient) -
            VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityY,
                                                                    VariableGradientEnum::Z>(
                primitive_variable_gradient);
        const Real partial_velocity_x_over_partial_z_minus_partial_velocity_z_over_partial_x =
            VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityX,
                                                                    VariableGradientEnum::Z>(
                primitive_variable_gradient) -
            VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityZ,
                                                                    VariableGradientEnum::X>(
                primitive_variable_gradient);
        const Real partial_velocity_y_over_partial_x_minus_partial_velocity_x_over_partial_y =
            VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityY,
                                                                    VariableGradientEnum::X>(
                primitive_variable_gradient) -
            VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityX,
                                                                    VariableGradientEnum::Y>(
                primitive_variable_gradient);
        return std::sqrt(partial_velocity_z_over_partial_y_minus_partial_velocity_y_over_partial_z *
                             partial_velocity_z_over_partial_y_minus_partial_velocity_y_over_partial_z +
                         partial_velocity_x_over_partial_z_minus_partial_velocity_z_over_partial_x *
                             partial_velocity_x_over_partial_z_minus_partial_velocity_z_over_partial_x +
                         partial_velocity_y_over_partial_x_minus_partial_velocity_x_over_partial_y *
                             partial_velocity_y_over_partial_x_minus_partial_velocity_x_over_partial_y);
      }
    case ViewVariableEnum::VelocityX:
      return Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::VelocityX>(
          computational_variable);
    case ViewVariableEnum::VelocityY:
      return Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::VelocityY>(
          computational_variable);
    case ViewVariableEnum::VelocityZ:
      return Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::VelocityZ>(
          computational_variable);
    case ViewVariableEnum::MachNumberX:
      return Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::VelocityX>(
                 computational_variable) /
             PhysicalModel<SimulationControl, PhysicalModelData>::computeSoundSpeedFromDensityPressure(
                 Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
                     computational_variable),
                 Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
                     computational_variable));
    case ViewVariableEnum::MachNumberY:
      return Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::VelocityY>(
                 computational_variable) /
             PhysicalModel<SimulationControl, PhysicalModelData>::computeSoundSpeedFromDensityPressure(
                 Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
                     computational_variable),
                 Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
                     computational_variable));
    case ViewVariableEnum::MachNumberZ:
      return Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::VelocityZ>(
                 computational_variable) /
             PhysicalModel<SimulationControl, PhysicalModelData>::computeSoundSpeedFromDensityPressure(
                 Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
                     computational_variable),
                 Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
                     computational_variable));
    case ViewVariableEnum::VorticityX:
      return VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityZ,
                                                                     VariableGradientEnum::Y>(
                 primitive_variable_gradient) -
             VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityY,
                                                                     VariableGradientEnum::Z>(
                 primitive_variable_gradient);
    case ViewVariableEnum::VorticityY:
      return VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityX,
                                                                     VariableGradientEnum::Z>(
                 primitive_variable_gradient) -
             VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityZ,
                                                                     VariableGradientEnum::X>(
                 primitive_variable_gradient);
    case ViewVariableEnum::VorticityZ:
      return VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityY,
                                                                     VariableGradientEnum::X>(
                 primitive_variable_gradient) -
             VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::VelocityX,
                                                                     VariableGradientEnum::Y>(
                 primitive_variable_gradient);
    case ViewVariableEnum::HeatFluxX:
      if constexpr (SimulationControl::kTransportModel != TransportModelEnum::None) {
        const Real temperature =
            PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
                Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                    computational_variable));
        return -PhysicalModel<SimulationControl, PhysicalModelData>::computeThermalConductivity(temperature) *
               VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::Temperature,
                                                                       VariableGradientEnum::X>(
                   primitive_variable_gradient);
      }
    case ViewVariableEnum::HeatFluxY:
      if constexpr (SimulationControl::kTransportModel != TransportModelEnum::None) {
        const Real temperature =
            PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
                Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                    computational_variable));
        return -PhysicalModel<SimulationControl, PhysicalModelData>::computeThermalConductivity(temperature) *
               VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::Temperature,
                                                                       VariableGradientEnum::Y>(
                   primitive_variable_gradient);
      }
    case ViewVariableEnum::HeatFluxZ:
      if constexpr (SimulationControl::kTransportModel != TransportModelEnum::None) {
        const Real temperature =
            PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
                Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                    computational_variable));
        return -PhysicalModel<SimulationControl, PhysicalModelData>::computeThermalConductivity(temperature) *
               VariableGradient<SimulationControl>::template getScalar<PrimitiveVariableEnum::Temperature,
                                                                       VariableGradientEnum::Z>(
                   primitive_variable_gradient);
      }
    case ViewVariableEnum::QCriterion: {
      const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& velocity_gradient =
          VariableGradient<SimulationControl>::template getVectorGradient<PrimitiveVariableEnum::Velocity>(
              primitive_variable_gradient);
      return (velocity_gradient.trace() * velocity_gradient.trace() - (velocity_gradient * velocity_gradient).trace()) *
             0.5_r;
    }
    case ViewVariableEnum::Lambda2:
      if constexpr (SimulationControl::kDimension == 3) {
        const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& velocity_gradient =
            VariableGradient<SimulationControl>::template getVectorGradient<PrimitiveVariableEnum::Velocity>(
                primitive_variable_gradient);
        const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension> symmetric_part =
            (velocity_gradient + velocity_gradient.transpose()) * 0.5_r;
        const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension> antisymmetric_part =
            (velocity_gradient - velocity_gradient.transpose()) * 0.5_r;
        const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension> eigenvalue_matrix =
            symmetric_part * symmetric_part + antisymmetric_part * antisymmetric_part;
        Eigen::SelfAdjointEigenSolver<Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>>
            eigen_solver(eigenvalue_matrix, Eigen::EigenvaluesOnly);
        return eigen_solver.eigenvalues()(1);
      }
    default:
      return 0.0_r;
    }
  }
};

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementViewSolver<VolumeElementTrait, SimulationControl>::computeVolumeElementViewVariable(
    const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver) {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, volume_element_solver.number_),
                    [&](const tbb::blocked_range<Isize>& range) -> void {
                      for (Isize i = range.begin(); i < range.end(); i++) {
                        this->view_variable_(i).convertComputationalFromConserved(
                            volume_element_solver.variable_basis_function_coefficient_(i));
                        if constexpr (IsEuler<SimulationControl::kEquationModel>) {
                          this->view_variable_(i).convertPrimitiveGradientFromConservedGradient(
                              volume_element_solver.variable_volume_gradient_basis_function_coefficient_(i));
                        } else if constexpr (IsNS<SimulationControl::kEquationModel>) {
                          this->view_variable_(i).convertPrimitiveGradientFromConservedGradient(
                              volume_element_solver.variable_gradient_basis_function_coefficient_(i));
                        }
                      }
                    });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline Eigen::Vector<Real, SimulationControl::kDimension> computeWallForce(
    const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh, const Isize element_index,
    const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kAllNodeNumber>&
        all_conserved_variable,
    const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                        AdjacencyElementTrait::kAllNodeNumber>& all_conserved_variable_gradient) {
  Eigen::Vector<Real, SimulationControl::kDimension> force = Eigen::Vector<Real, SimulationControl::kDimension>::Zero();
  for (Isize i = 0; i < AdjacencyElementTrait::kQuadratureNumber; i++) {
    const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> quadrature_node_conserved_variable =
        all_conserved_variable * adjacency_element_mesh.nodal_basis_function_.row(i).transpose();
    Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber> quadrature_node_computational_variable;
    Variable<SimulationControl>::convertComputationalFromConserved(quadrature_node_conserved_variable,
                                                                   quadrature_node_computational_variable);
    const Eigen::Vector<Real, SimulationControl::kDimension> normal_vector =
        adjacency_element_mesh.normal_vector_(element_index).col(i);
    Eigen::Vector<Real, SimulationControl::kDimension> traction =
        Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
            quadrature_node_computational_variable) *
        normal_vector;
    if constexpr (IsNS<SimulationControl::kEquationModel>) {
      const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
          quadrature_node_conserved_variable_gradient =
              all_conserved_variable_gradient * adjacency_element_mesh.nodal_basis_function_.row(i).transpose();
      Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
          quadrature_node_primitive_variable_gradient;
      VariableGradient<SimulationControl>::convertPrimitiveFromConserved(quadrature_node_computational_variable,
                                                                         quadrature_node_conserved_variable_gradient,
                                                                         quadrature_node_primitive_variable_gradient);
      Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kConservedVariableNumber> viscous_raw_flux;
      ViscousFlux<SimulationControl>::computeRawFlux(quadrature_node_computational_variable,
                                                     quadrature_node_primitive_variable_gradient, viscous_raw_flux);
      traction.noalias() -=
          RawFlux<SimulationControl>::template getVectorDimension<ConservedVariableEnum::Momentum>(viscous_raw_flux) *
          normal_vector;
    }
    force += traction * adjacency_element_mesh.jacobian_determinant_multiply_weight_(element_index)(i);
  }
  return force;
}

template <typename AdjacencyElementTrait, typename SimulationControl>
template <typename VolumeElementTrait>
inline void
AdjacencyElementViewSolver<AdjacencyElementTrait, SimulationControl>::computeAdjacencyPerElementViewVariable(
    const Mesh<SimulationControl>& mesh, const Solver<SimulationControl>& solver, const Isize element_local_index) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  const Isize element_index = adjacency_element_mesh.interior_number_ + element_local_index;
  const AdjacencyParent& parent = adjacency_element_mesh.left_parent_(element_index);
  const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
      solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
  const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>&
      variable_basis_function_coefficient = volume_element_solver.variable_basis_function_coefficient_(parent.index_);
  Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kAllNodeNumber>
      all_conserved_variable;
  Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                AdjacencyElementTrait::kAllNodeNumber>
      all_conserved_variable_gradient;
  const Isize node_start = VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(parent.adjacency_sequence_)];
  for (Isize i = 0; i < AdjacencyElementTrait::kAllNodeNumber; i++) {
    const Isize volume_node = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_start + i)];
    all_conserved_variable.col(i) = variable_basis_function_coefficient.col(volume_node);
    if constexpr (IsEuler<SimulationControl::kEquationModel>) {
      all_conserved_variable_gradient.col(i) =
          volume_element_solver.variable_volume_gradient_basis_function_coefficient_(parent.index_).col(volume_node);
    } else if constexpr (IsNS<SimulationControl::kEquationModel>) {
      if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
        all_conserved_variable_gradient.col(i) =
            volume_element_solver.variable_gradient_basis_function_coefficient_(parent.index_).col(volume_node);
      }
    }
  }
  // Reconstruct unstabilized BR2 boundary gradient G_base + r_f offline without retaining a separate vol_grad buffer.
  if constexpr (IsNS<SimulationControl::kEquationModel> && SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
        mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    const Eigen::Map<const Eigen::Vector<Isize, AdjacencyElementTrait::kAllNodeNumber>> node_index(
        VolumeElementTrait::kPerAdjacencyNodeIndex.data() + node_start);
    const Eigen::Matrix<Real, VolumeElementTrait::kBasisFunctionNumber, VolumeElementTrait::kBasisFunctionNumber>&
        mass_inverse = volume_element_mesh.local_mass_matrix_inverse_(parent.index_);
    Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                  AdjacencyElementTrait::kAllNodeNumber>
        projection;
    static_for<VolumeElementTrait::kAdjacencyNumber>([&]<Usize I> {
      if constexpr (VolumeElementTrait::kPerAdjacencyNodeNumber[I] == AdjacencyElementTrait::kAllNodeNumber) {
        if (static_cast<Isize>(I) == parent.adjacency_sequence_) {
          volume_element_solver.template computeAdjacencyGradientFaceProjection<I>(volume_element_mesh, parent.index_,
                                                                                   projection);
        }
      }
    });
    all_conserved_variable_gradient.noalias() =
        volume_element_solver.variable_volume_gradient_residual_(parent.index_) *
            mass_inverse(Eigen::placeholders::all, node_index) +
        projection * mass_inverse(node_index, node_index);
  }
  this->view_variable_(element_local_index).convertComputationalFromConserved(all_conserved_variable);
  this->view_variable_(element_local_index)
      .convertPrimitiveGradientFromConservedGradient(all_conserved_variable_gradient);
  if constexpr (SimulationControl::kDimension >= 2) {
    if (isWall(adjacency_element_mesh.boundary_condition_type_(element_index))) {
      this->force_.col(element_local_index) = computeWallForce<AdjacencyElementTrait, SimulationControl>(
          adjacency_element_mesh, element_index, all_conserved_variable, all_conserved_variable_gradient);
    }
  }
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementViewSolver<AdjacencyElementTrait, SimulationControl>::computeAdjacencyElementViewVariable(
    const Mesh<SimulationControl>& mesh, const Solver<SimulationControl>& solver) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(tbb::blocked_range<Isize>(0, adjacency_element_mesh.boundary_number_),
                    [&](const tbb::blocked_range<Isize>& range) -> void {
                      for (Isize i = range.begin(); i < range.end(); i++) {
                        const Isize element_index = i + adjacency_element_mesh.interior_number_;
                        const Isize parent_gmsh_type = adjacency_element_mesh.left_parent_(element_index).gmsh_type_;
                        dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
                            parent_gmsh_type, [&]<typename VolumeElementTrait>() -> void {
                              this->template computeAdjacencyPerElementViewVariable<VolumeElementTrait>(mesh, solver,
                                                                                                        i);
                            });
                      }
                    });
}

template <typename SimulationControl>
inline void ViewSolver<SimulationControl>::computeViewVariable(const Mesh<SimulationControl>& mesh,
                                                               const Solver<SimulationControl>& solver) {
  if constexpr (SimulationControl::kDimension == 1) {
    this->line_.computeVolumeElementViewVariable(solver.line_);
    this->point_.computeAdjacencyElementViewVariable(mesh, solver);
  } else if constexpr (SimulationControl::kDimension == 2) {
    if constexpr (HasTriangle<SimulationControl::kMeshModel>) {
      this->triangle_.computeVolumeElementViewVariable(solver.triangle_);
    }
    if constexpr (HasQuadrangle<SimulationControl::kMeshModel>) {
      this->quadrangle_.computeVolumeElementViewVariable(solver.quadrangle_);
    }
    this->line_.computeAdjacencyElementViewVariable(mesh, solver);
  } else if constexpr (SimulationControl::kDimension == 3) {
    if constexpr (HasTetrahedron<SimulationControl::kMeshModel>) {
      this->tetrahedron_.computeVolumeElementViewVariable(solver.tetrahedron_);
    }
    if constexpr (HasPyramid<SimulationControl::kMeshModel>) {
      this->pyramid_.computeVolumeElementViewVariable(solver.pyramid_);
    }
    if constexpr (HasHexahedron<SimulationControl::kMeshModel>) {
      this->hexahedron_.computeVolumeElementViewVariable(solver.hexahedron_);
    }
    if constexpr (HasAdjacencyTriangle<SimulationControl::kMeshModel>) {
      this->triangle_.computeAdjacencyElementViewVariable(mesh, solver);
    }
    if constexpr (HasAdjacencyQuadrangle<SimulationControl::kMeshModel>) {
      this->quadrangle_.computeAdjacencyElementViewVariable(mesh, solver);
    }
  }
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::stepView(Mesh<SimulationControl>& mesh,
                                                ViewSolver<SimulationControl>& view_solver,
                                                const std::filesystem::path& raw_binary_path) {
  this->readRawBinary(raw_binary_path, view_solver.time_);
  this->rotateMesh(mesh, view_solver.time_);
  this->updateBoundaryVariable(mesh, view_solver.time_);
  this->updateInterfaceVariable(mesh);
  this->computeVolumeGradientQuadrature(mesh);
  if constexpr (IsNS<SimulationControl::kEquationModel>) {
    this->computeAdjacencyGradientQuadrature(mesh);
  }
  this->updateGradientBasisFunctionCoefficient(mesh);
  view_solver.computeViewVariable(mesh, *this);
}

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_VIEW_SOLVER_CPP_
