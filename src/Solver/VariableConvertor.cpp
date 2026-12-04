/**
 * @file VariableConvertor.cpp
 * @brief The head file of SubrosaDG variable convertor.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-11-06
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_VARIABLE_CONVERTOR_CPP_
#define SUBROSA_DG_VARIABLE_CONVERTOR_CPP_

#include <Eigen/Core>
#include <sycl/sycl.hpp>

#include "Mesh/ReadControl.cpp"
#include "Solver/PhysicalModel.cpp"
#include "Solver/SimulationControl.cpp"
#include "Solver/SolveControl.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Concept.cpp"
#include "Utils/Enum.cpp"
#include "Utils/MatrixDevice.cpp"

namespace SubrosaDG {

template <typename SimulationControl>
struct VariableIndex {
  template <ConservedVariableEnum ConservedVariableType>
  static consteval int get() {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      if constexpr (ConservedVariableType == ConservedVariableEnum::Density) {
        return 0;
      } else if constexpr (ConservedVariableType == ConservedVariableEnum::Momentum ||
                           ConservedVariableType == ConservedVariableEnum::MomentumX) {
        return 1;
      } else if constexpr (ConservedVariableType == ConservedVariableEnum::MomentumY) {
        return 2;
      } else if constexpr (ConservedVariableType == ConservedVariableEnum::MomentumZ) {
        return 3;
      } else if constexpr (ConservedVariableType == ConservedVariableEnum::DensityTotalEnergy) {
        return SimulationControl::kDimension + 1;
      }
    }
    if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      if constexpr (ConservedVariableType == ConservedVariableEnum::Density) {
        return 0;
      } else if constexpr (ConservedVariableType == ConservedVariableEnum::Momentum ||
                           ConservedVariableType == ConservedVariableEnum::MomentumX) {
        return 1;
      } else if constexpr (ConservedVariableType == ConservedVariableEnum::MomentumY) {
        return 2;
      } else if constexpr (ConservedVariableType == ConservedVariableEnum::MomentumZ) {
        return 3;
      } else if constexpr (ConservedVariableType == ConservedVariableEnum::DensityInternalEnergy) {
        return SimulationControl::kDimension + 1;
      }
    }
  }

  template <ComputationalVariableEnum ComputationalVariableType>
  static consteval int get() {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      if constexpr (ComputationalVariableType == ComputationalVariableEnum::Density) {
        return 0;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::Velocity ||
                           ComputationalVariableType == ComputationalVariableEnum::VelocityX) {
        return 1;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::VelocityY) {
        return 2;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::VelocityZ) {
        return 3;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::InternalEnergy) {
        return SimulationControl::kDimension + 1;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::Pressure) {
        return SimulationControl::kDimension + 2;
      }
    }
    if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      if constexpr (ComputationalVariableType == ComputationalVariableEnum::Density) {
        return 0;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::Velocity ||
                           ComputationalVariableType == ComputationalVariableEnum::VelocityX) {
        return 1;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::VelocityY) {
        return 2;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::VelocityZ) {
        return 3;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::InternalEnergy) {
        return SimulationControl::kDimension + 1;
      } else if constexpr (ComputationalVariableType == ComputationalVariableEnum::Pressure) {
        return SimulationControl::kDimension + 2;
      }
    }
  }

  template <PrimitiveVariableEnum PrimitiveVariableType>
  static consteval int get() {
    if constexpr (IsEuler<SimulationControl::kEquationModel> || IsNS<SimulationControl::kEquationModel>) {
      if constexpr (PrimitiveVariableType == PrimitiveVariableEnum::Density) {
        return 0;
      } else if constexpr (PrimitiveVariableType == PrimitiveVariableEnum::Velocity ||
                           PrimitiveVariableType == PrimitiveVariableEnum::VelocityX) {
        return 1;
      } else if constexpr (PrimitiveVariableType == PrimitiveVariableEnum::VelocityY) {
        return 2;
      } else if constexpr (PrimitiveVariableType == PrimitiveVariableEnum::VelocityZ) {
        return 3;
      } else if constexpr (PrimitiveVariableType == PrimitiveVariableEnum::Temperature) {
        return SimulationControl::kDimension + 1;
      }
    }
  }

  template <VariableGradientEnum VariableGradientType>
  static consteval int get() {
    if constexpr (VariableGradientType == VariableGradientEnum::X) {
      return 0;
    } else if constexpr (VariableGradientType == VariableGradientEnum::Y) {
      return 1;
    } else if constexpr (VariableGradientType == VariableGradientEnum::Z) {
      return 2;
    }
  }
};

template <typename SimulationControl>
struct Variable {
  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalar(VectorType&& variable) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable(kVariableIndex);
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getVector(VectorType&& variable) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable(Eigen::seqN(Eigen::fix<kVariableIndex>, Eigen::fix<SimulationControl::kDimension>));
  }

  static void convertConservedFromComputational(
      const Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable,
      Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& conserved_variable) {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      const Real density = getScalar<ComputationalVariableEnum::Density>(computational_variable);
      Variable<SimulationControl>::template getScalar<ConservedVariableEnum::Density>(conserved_variable) = density;
      const Eigen::Ref<const Eigen::Vector<Real, SimulationControl::kDimension>> velocity =
          Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(computational_variable);
      Variable<SimulationControl>::template getVector<ConservedVariableEnum::Momentum>(conserved_variable) =
          density * velocity;
      Variable<SimulationControl>::template getScalar<ConservedVariableEnum::DensityTotalEnergy>(conserved_variable) =
          density * (Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                         computational_variable) +
                     velocity.squaredNorm() / 2.0_r);
    } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      const Real density =
          Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable);
      Variable<SimulationControl>::template getScalar<ConservedVariableEnum::Density>(conserved_variable) = density;
      Variable<SimulationControl>::template getVector<ConservedVariableEnum::Momentum>(conserved_variable) =
          density *
          Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(computational_variable);
      Variable<SimulationControl>::template getScalar<ConservedVariableEnum::DensityInternalEnergy>(
          conserved_variable) =
          density * Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                        computational_variable);
    }
  }

  static void convertComputationalFromConserved(
      const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& conserved_variable,
      Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable) {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      const Real density =
          Variable<SimulationControl>::template getScalar<ConservedVariableEnum::Density>(conserved_variable);
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable) =
          density;
      const Eigen::Vector<Real, SimulationControl::kDimension> velocity =
          Variable<SimulationControl>::template getVector<ConservedVariableEnum::Momentum>(conserved_variable) /
          density;
      Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(computational_variable) =
          velocity;
      const Real internal_energy =
          Variable<SimulationControl>::template getScalar<ConservedVariableEnum::DensityTotalEnergy>(
              conserved_variable) /
              density -
          velocity.squaredNorm() / 2.0_r;
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
          computational_variable) = internal_energy;
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(computational_variable) =
          PhysicalModel<SimulationControl, PhysicalModelData>::computePressureFromDensityInternalEnergy(
              density, internal_energy);
    } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      const Real density =
          Variable<SimulationControl>::template getScalar<ConservedVariableEnum::Density>(conserved_variable);
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable) =
          density;
      Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(computational_variable) =
          Variable<SimulationControl>::template getVector<ConservedVariableEnum::Momentum>(conserved_variable) /
          density;
      const Real internal_energy =
          Variable<SimulationControl>::template getScalar<ConservedVariableEnum::DensityInternalEnergy>(
              conserved_variable) /
          density;
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
          computational_variable) = internal_energy;
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(computational_variable) =
          PhysicalModel<SimulationControl, PhysicalModelData>::computePressureFromDensityInternalEnergy(
              density, internal_energy);
    }
  }

  static void convertComputationalFromPrimitive(
      const Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber>& primitive_variable,
      Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable) {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      const Real density =
          Variable<SimulationControl>::template getScalar<PrimitiveVariableEnum::Density>(primitive_variable);
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable) =
          density;
      Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(computational_variable) =
          Variable<SimulationControl>::template getVector<PrimitiveVariableEnum::Velocity>(primitive_variable);
      const Real internal_energy =
          PhysicalModel<SimulationControl, PhysicalModelData>::computeInternalEnergyFromTemperature(
              Variable<SimulationControl>::template getScalar<PrimitiveVariableEnum::Temperature>(primitive_variable));
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
          computational_variable) = internal_energy;
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(computational_variable) =
          PhysicalModel<SimulationControl, PhysicalModelData>::computePressureFromDensityInternalEnergy(
              density, internal_energy);
    } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      const Real density =
          Variable<SimulationControl>::template getScalar<PrimitiveVariableEnum::Density>(primitive_variable);
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable) =
          density;
      Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(computational_variable) =
          Variable<SimulationControl>::template getVector<PrimitiveVariableEnum::Velocity>(primitive_variable);
      const Real internal_energy =
          PhysicalModel<SimulationControl, PhysicalModelData>::computeInternalEnergyFromTemperature(
              Variable<SimulationControl>::template getScalar<PrimitiveVariableEnum::Temperature>(primitive_variable));
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
          computational_variable) = internal_energy;
      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(computational_variable) =
          PhysicalModel<SimulationControl, PhysicalModelData>::computePressureFromDensityInternalEnergy(
              density, internal_energy);
    }
  }
};

template <typename SimulationControl>
struct VariableDevice {
  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalar(VectorType&& variable) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable(kVariableIndex);
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getVector(VectorType&& variable) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable.slice(Device::Slice<SimulationControl::kDimension>::seqN(kVariableIndex));
  }

  static void convertConservedFromComputational(
      const Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable,
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>& conserved_variable) {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      const Real density = VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable);
      VariableDevice<SimulationControl>::template getScalar<ConservedVariableEnum::Density>(conserved_variable) =
          density;
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> velocity =
          VariableDevice<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
              computational_variable);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> momentum =
          VariableDevice<SimulationControl>::template getVector<ConservedVariableEnum::Momentum>(conserved_variable);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        momentum(m) = density * velocity(m);
      }
      VariableDevice<SimulationControl>::template getScalar<ConservedVariableEnum::DensityTotalEnergy>(
          conserved_variable) =
          density * (VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                         computational_variable) +
                     velocity.squaredNorm() / 2.0_r);
    } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      const Real density = VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable);
      VariableDevice<SimulationControl>::template getScalar<ConservedVariableEnum::Density>(conserved_variable) =
          density;
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> velocity =
          VariableDevice<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
              computational_variable);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> momentum =
          VariableDevice<SimulationControl>::template getVector<ConservedVariableEnum::Momentum>(conserved_variable);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        momentum(m) = density * velocity(m);
      }
      VariableDevice<SimulationControl>::template getScalar<ConservedVariableEnum::DensityInternalEnergy>(
          conserved_variable) =
          density * VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                        computational_variable);
    }
  }

  static void convertComputationalFromConserved(
      const Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>& conserved_variable,
      Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable) {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      const Real density =
          VariableDevice<SimulationControl>::template getScalar<ConservedVariableEnum::Density>(conserved_variable);
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable) = density;
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> momentum =
          VariableDevice<SimulationControl>::template getVector<ConservedVariableEnum::Momentum>(conserved_variable);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> velocity =
          VariableDevice<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
              computational_variable);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        velocity(m) = momentum(m) / density;
      }
      const Real internal_energy =
          VariableDevice<SimulationControl>::template getScalar<ConservedVariableEnum::DensityTotalEnergy>(
              conserved_variable) /
              density -
          velocity.squaredNorm() / 2.0_r;
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
          computational_variable) = internal_energy;
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
          computational_variable) =
          PhysicalModel<SimulationControl, PhysicalModelData>::computePressureFromDensityInternalEnergy(
              density, internal_energy);
    } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      const Real density =
          VariableDevice<SimulationControl>::template getScalar<ConservedVariableEnum::Density>(conserved_variable);
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable) = density;
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> momentum =
          VariableDevice<SimulationControl>::template getVector<ConservedVariableEnum::Momentum>(conserved_variable);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> velocity =
          VariableDevice<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
              computational_variable);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        velocity(m) = momentum(m) / density;
      }
      const Real internal_energy =
          VariableDevice<SimulationControl>::template getScalar<ConservedVariableEnum::DensityInternalEnergy>(
              conserved_variable) /
          density;
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
          computational_variable) = internal_energy;
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
          computational_variable) =
          PhysicalModel<SimulationControl, PhysicalModelData>::computePressureFromDensityInternalEnergy(
              density, internal_energy);
    }
  }

  static void convertComputationalFromPrimitive(
      const Device::StaticVector<Real, SimulationControl::kPrimitiveVariableNumber>& primitive_variable,
      Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable) {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      const Real density =
          VariableDevice<SimulationControl>::template getScalar<PrimitiveVariableEnum::Density>(primitive_variable);
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable) = density;
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> velocity =
          VariableDevice<SimulationControl>::template getVector<PrimitiveVariableEnum::Velocity>(primitive_variable);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> computational_velocity =
          VariableDevice<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
              computational_variable);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        computational_velocity(m) = velocity(m);
      }
      const Real internal_energy =
          PhysicalModel<SimulationControl, PhysicalModelData>::computeInternalEnergyFromTemperature(
              VariableDevice<SimulationControl>::template getScalar<PrimitiveVariableEnum::Temperature>(
                  primitive_variable));
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
          computational_variable) = internal_energy;
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
          computational_variable) =
          PhysicalModel<SimulationControl, PhysicalModelData>::computePressureFromDensityInternalEnergy(
              density, internal_energy);
    } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      const Real density =
          VariableDevice<SimulationControl>::template getScalar<PrimitiveVariableEnum::Density>(primitive_variable);
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable) = density;
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> velocity =
          VariableDevice<SimulationControl>::template getVector<PrimitiveVariableEnum::Velocity>(primitive_variable);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> computational_velocity =
          VariableDevice<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
              computational_variable);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        computational_velocity(m) = velocity(m);
      }
      const Real internal_energy =
          PhysicalModel<SimulationControl, PhysicalModelData>::computeInternalEnergyFromTemperature(
              VariableDevice<SimulationControl>::template getScalar<PrimitiveVariableEnum::Temperature>(
                  primitive_variable));
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
          computational_variable) = internal_energy;
      VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
          computational_variable) =
          PhysicalModel<SimulationControl, PhysicalModelData>::computePressureFromDensityInternalEnergy(
              density, internal_energy);
    }
  }
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementVariable {
  static void get(const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
                  const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver,
                  Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& quadrature_node_conserved_variable,
                  const Isize element_index, const Isize quadrature_sequence) {
    quadrature_node_conserved_variable.noalias() =
        volume_element_solver.variable_basis_function_coefficient_(element_index) *
        volume_element_mesh.nodal_basis_function_.row(quadrature_sequence).transpose();
  }

  static void getRotationVelocity(
      const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
      const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver,
      Eigen::Vector<Real, SimulationControl::kDimension>& quadrature_node_rotation_velocity, const Isize element_index,
      const Isize quadrature_sequence) {
    quadrature_node_rotation_velocity.noalias() =
        volume_element_solver.variable_rotation_velocity_coefficient_(element_index) *
        volume_element_mesh.nodal_basis_function_.row(quadrature_sequence).transpose();
  }
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementVariableDevice {
  static void get(
      const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
      const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver,
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>& quadrature_node_conserved_variable,
      const Isize element_index, const Isize quadrature_sequence) {
    const Device::View<const Device::Matrix<Real, SimulationControl::kConservedVariableNumber,
                                            VolumeElementTrait::kBasisFunctionNumber>>
        variable_basis_function_coefficient = volume_element_solver.variable_basis_function_coefficient_.view(
            element_index, volume_element_solver.number_);
    quadrature_node_conserved_variable.setZero();
    for (Isize n = 0; n < VolumeElementTrait::kBasisFunctionNumber; n++) {
      const Real basis_value = volume_element_mesh.nodal_basis_function_(quadrature_sequence, n);
#pragma unroll
      for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
        quadrature_node_conserved_variable(m) += variable_basis_function_coefficient(m, n) * basis_value;
      }
    }
  }

  static void getRotationVelocity(
      const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
      const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver,
      Device::StaticVector<Real, SimulationControl::kDimension>& quadrature_node_rotation_velocity,
      const Isize element_index, const Isize quadrature_sequence) {
    const Device::View<
        const Device::Matrix<Real, SimulationControl::kDimension, VolumeElementTrait::kBasisFunctionNumber>>
        variable_rotation_velocity_coefficient = volume_element_solver.variable_rotation_velocity_coefficient_.view(
            element_index, volume_element_solver.number_);
    quadrature_node_rotation_velocity.setZero();
    for (Isize n = 0; n < VolumeElementTrait::kBasisFunctionNumber; n++) {
      const Real basis_value = volume_element_mesh.nodal_basis_function_(quadrature_sequence, n);
#pragma unroll
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        quadrature_node_rotation_velocity(m) += variable_rotation_velocity_coefficient(m, n) * basis_value;
      }
    }
  }
};

template <typename AdjacencyElementTrait, typename VolumeElementTrait, int RowCount>
inline void interpolateVolumeFaceNodes(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
    const Eigen::Matrix<Real, RowCount, VolumeElementTrait::kBasisFunctionNumber>& volume_coefficient,
    Eigen::Matrix<Real, RowCount, AdjacencyElementTrait::kQuadratureNumber>& quadrature_variable,
    const Isize adjacency_sequence_in_parent) {
  const Eigen::Map<const Eigen::Vector<Isize, AdjacencyElementTrait::kBasisFunctionNumber>> node_index(
      VolumeElementTrait::kPerAdjacencyNodeIndex.data() +
      VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(adjacency_sequence_in_parent)]);
  const Eigen::Map<
      const Eigen::Matrix<Real, AdjacencyElementTrait::kQuadratureNumber, AdjacencyElementTrait::kBasisFunctionNumber>>
      nodal_adjacency_basis_function(
          volume_element_mesh.nodal_adjacency_basis_function_.data() +
          VolumeElementTrait::kAdjacencyBasisValueSequence[static_cast<Usize>(adjacency_sequence_in_parent)]);
  const Eigen::Matrix<Real, RowCount, AdjacencyElementTrait::kBasisFunctionNumber> face_coefficient =
      volume_coefficient(Eigen::placeholders::all, node_index);
  quadrature_variable.noalias() = face_coefficient * nodal_adjacency_basis_function.transpose();
}

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementVariable {
  static void get(const Mesh<SimulationControl>& mesh, const Solver<SimulationControl>& solver,
                  Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber,
                                AdjacencyElementTrait::kQuadratureNumber>& conserved_variable,
                  const AdjacencyParent& parent) {
    dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
        parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
          const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
              mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
          const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
              solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
          interpolateVolumeFaceNodes<AdjacencyElementTrait, VolumeElementTrait>(
              volume_element_mesh, volume_element_solver.variable_basis_function_coefficient_(parent.index_),
              conserved_variable, parent.adjacency_sequence_);
        });
  }

  static void getRotationVelocity(
      const Mesh<SimulationControl>& mesh, const Solver<SimulationControl>& solver,
      Eigen::Matrix<Real, SimulationControl::kDimension, AdjacencyElementTrait::kQuadratureNumber>& rotation_velocity,
      const AdjacencyParent& parent) {
    dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
        parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
          const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
              mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
          const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
              solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
          interpolateVolumeFaceNodes<AdjacencyElementTrait, VolumeElementTrait>(
              volume_element_mesh, volume_element_solver.variable_rotation_velocity_coefficient_(parent.index_),
              rotation_velocity, parent.adjacency_sequence_);
        });
  }
};

template <typename AdjacencyElementTrait, typename VolumeElementTrait, int RowCount, int ElementBlock,
          int ThreadPerElement>
inline void loadVolumeFaceNodesToShared(
    const Device::View<const Device::Matrix<Real, RowCount, VolumeElementTrait::kBasisFunctionNumber>>&
        volume_coefficient,
    const Device::ElementWorkItem<ElementBlock, ThreadPerElement>& work_item, const Isize adjacency_sequence_in_parent,
    Device::SharedMatrix<Real, RowCount, AdjacencyElementTrait::kBasisFunctionNumber, ElementBlock>&
        shared_coefficient) {
  const Isize node_offset =
      VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(adjacency_sequence_in_parent)];
  constexpr Isize kTotalCount = RowCount * AdjacencyElementTrait::kBasisFunctionNumber;
  for (Isize index = work_item.local_thread_; index < kTotalCount; index += ThreadPerElement) {
    const Isize component = index / AdjacencyElementTrait::kBasisFunctionNumber;
    const Isize face_node = index % AdjacencyElementTrait::kBasisFunctionNumber;
    const Isize volume_node = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_offset + face_node)];
    shared_coefficient(component, face_node) = volume_coefficient(component, volume_node);
  }
}

template <typename AdjacencyElementTrait, typename VolumeElementTrait, int RowCount, int ElementBlock>
inline void interpolateFaceFromShared(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
    const Device::SharedMatrix<Real, RowCount, AdjacencyElementTrait::kBasisFunctionNumber, ElementBlock>&
        shared_coefficient,
    Device::StaticVector<Real, RowCount>& quadrature_node_variable, const Isize adjacency_sequence_in_parent,
    const Isize quadrature_sequence) {
  const Isize value_offset =
      VolumeElementTrait::kAdjacencyBasisValueSequence[static_cast<Usize>(adjacency_sequence_in_parent)] +
      quadrature_sequence;
#pragma unroll
  for (Isize component = 0; component < RowCount; component++) {
    quadrature_node_variable(component) = 0.0_r;
  }
  for (Isize face_node = 0; face_node < AdjacencyElementTrait::kBasisFunctionNumber; face_node++) {
    const Real basis_value = volume_element_mesh.nodal_adjacency_basis_function_(
        value_offset + face_node * AdjacencyElementTrait::kQuadratureNumber);
#pragma unroll
    for (Isize component = 0; component < RowCount; component++) {
      quadrature_node_variable(component) += shared_coefficient(component, face_node) * basis_value;
    }
  }
}

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementVariableDevice {
  template <int ElementBlock, int ThreadPerElement>
  static void loadAndInterpolate(
      const MeshDevice<SimulationControl>& mesh, const SolverDevice<SimulationControl>& solver,
      const Device::ElementWorkItem<ElementBlock, ThreadPerElement>& work_item,
      const sycl::local_accessor<Real, 1>& shared_buffer,
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>& quadrature_node_conserved_variable,
      const AdjacencyParent& parent, const Isize quadrature_sequence, const bool valid_quadrature) {
    Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kBasisFunctionNumber,
                         ElementBlock>
        shared_conserved{shared_buffer, work_item.local_element_};
    if (work_item.isValid()) {
      dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
          parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
            const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
                solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
            const Device::View<const Device::Matrix<Real, SimulationControl::kConservedVariableNumber,
                                                    VolumeElementTrait::kBasisFunctionNumber>>
                variable_basis_function_coefficient = volume_element_solver.variable_basis_function_coefficient_.view(
                    parent.index_, volume_element_solver.number_);
            loadVolumeFaceNodesToShared<AdjacencyElementTrait, VolumeElementTrait>(
                variable_basis_function_coefficient, work_item, parent.adjacency_sequence_, shared_conserved);
          });
    }
    work_item.barrier();
    if (valid_quadrature) {
      dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
          parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
            const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
                mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
            interpolateFaceFromShared<AdjacencyElementTrait, VolumeElementTrait>(
                volume_element_mesh, shared_conserved, quadrature_node_conserved_variable, parent.adjacency_sequence_,
                quadrature_sequence);
          });
    }
    work_item.barrier();
  }

  template <int ElementBlock, int ThreadPerElement>
  static void loadAndInterpolateRotationVelocity(
      const MeshDevice<SimulationControl>& mesh, const SolverDevice<SimulationControl>& solver,
      const Device::ElementWorkItem<ElementBlock, ThreadPerElement>& work_item,
      const sycl::local_accessor<Real, 1>& shared_buffer,
      Device::StaticVector<Real, SimulationControl::kDimension>& quadrature_node_rotation_velocity,
      const AdjacencyParent& parent, const Isize quadrature_sequence, const bool valid_quadrature) {
    Device::SharedMatrix<Real, SimulationControl::kDimension, AdjacencyElementTrait::kBasisFunctionNumber, ElementBlock>
        shared_velocity{shared_buffer, work_item.local_element_};
    if (work_item.isValid()) {
      dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
          parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
            const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
                solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
            const Device::View<
                const Device::Matrix<Real, SimulationControl::kDimension, VolumeElementTrait::kBasisFunctionNumber>>
                variable_rotation_velocity_coefficient =
                    volume_element_solver.variable_rotation_velocity_coefficient_.view(parent.index_,
                                                                                       volume_element_solver.number_);
            loadVolumeFaceNodesToShared<AdjacencyElementTrait, VolumeElementTrait>(
                variable_rotation_velocity_coefficient, work_item, parent.adjacency_sequence_, shared_velocity);
          });
    }
    work_item.barrier();
    if (valid_quadrature) {
      dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
          parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
            const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
                mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
            interpolateFaceFromShared<AdjacencyElementTrait, VolumeElementTrait>(
                volume_element_mesh, shared_velocity, quadrature_node_rotation_velocity, parent.adjacency_sequence_,
                quadrature_sequence);
          });
    }
    work_item.barrier();
  }
};

template <typename SimulationControl>
struct VariableGradient {
  template <auto VariableType, VariableGradientEnum VariableGradientType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalar(VectorType&& variable_gradient) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable_gradient(kVariableIndex * SimulationControl::kDimension +
                             VariableIndex<SimulationControl>::template get<VariableGradientType>());
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalarGradient(VectorType&& variable_gradient) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable_gradient(Eigen::seqN(Eigen::fix<kVariableIndex * SimulationControl::kDimension>,
                                         Eigen::fix<SimulationControl::kDimension>));
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getVectorGradient(VectorType&& variable_gradient) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable_gradient(Eigen::seqN(Eigen::fix<kVariableIndex * SimulationControl::kDimension>,
                                         Eigen::fix<SimulationControl::kDimension * SimulationControl::kDimension>))
        .reshaped(SimulationControl::kDimension, SimulationControl::kDimension);
  }

  static void convertPrimitiveFromConserved(
      const Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable,
      const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>&
          conserved_variable_gradient,
      Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>&
          primitive_variable_gradient) {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      const Real density =
          Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable);
      const Eigen::Ref<const Eigen::Vector<Real, SimulationControl::kDimension>> density_gradient =
          VariableGradient<SimulationControl>::template getScalarGradient<ConservedVariableEnum::Density>(
              conserved_variable_gradient);
      VariableGradient<SimulationControl>::template getScalarGradient<PrimitiveVariableEnum::Density>(
          primitive_variable_gradient) = density_gradient;
      const Eigen::Ref<const Eigen::Vector<Real, SimulationControl::kDimension>> velocity =
          Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(computational_variable);
      const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension> velocity_gradient =
          (VariableGradient<SimulationControl>::template getVectorGradient<ConservedVariableEnum::Momentum>(
               conserved_variable_gradient) -
           density_gradient * velocity.transpose()) /
          density;
      VariableGradient<SimulationControl>::template getVectorGradient<PrimitiveVariableEnum::Velocity>(
          primitive_variable_gradient) = velocity_gradient;
      const Real total_energy =
          Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
              computational_variable) +
          velocity.squaredNorm() / 2.0_r;
      const Eigen::Vector<Real, SimulationControl::kDimension> internal_energy_gradient =
          (VariableGradient<SimulationControl>::template getScalarGradient<ConservedVariableEnum::DensityTotalEnergy>(
               conserved_variable_gradient) -
           density_gradient * total_energy) /
              density -
          velocity_gradient * velocity;
      Eigen::Vector<Real, SimulationControl::kDimension> temperature_gradient;
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        temperature_gradient(m) =
            PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
                internal_energy_gradient(m));
      }
      VariableGradient<SimulationControl>::template getScalarGradient<PrimitiveVariableEnum::Temperature>(
          primitive_variable_gradient) = temperature_gradient;
    } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      const Real density =
          Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(computational_variable);
      const Eigen::Ref<const Eigen::Vector<Real, SimulationControl::kDimension>> density_gradient =
          VariableGradient<SimulationControl>::template getScalarGradient<ConservedVariableEnum::Density>(
              conserved_variable_gradient);
      VariableGradient<SimulationControl>::template getScalarGradient<PrimitiveVariableEnum::Density>(
          primitive_variable_gradient) = density_gradient;
      VariableGradient<SimulationControl>::template getVectorGradient<PrimitiveVariableEnum::Velocity>(
          primitive_variable_gradient) =
          (VariableGradient<SimulationControl>::template getVectorGradient<ConservedVariableEnum::Momentum>(
               conserved_variable_gradient) -
           density_gradient * Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
                                  computational_variable)
                                  .transpose()) /
          density;
      const Eigen::Vector<Real, SimulationControl::kDimension> internal_energy_gradient =
          (VariableGradient<SimulationControl>::template getScalarGradient<
               ConservedVariableEnum::DensityInternalEnergy>(conserved_variable_gradient) -
           density_gradient *
               Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                   computational_variable)) /
          density;
      Eigen::Vector<Real, SimulationControl::kDimension> temperature_gradient;
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        temperature_gradient(m) =
            PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
                internal_energy_gradient(m));
      }
      VariableGradient<SimulationControl>::template getScalarGradient<PrimitiveVariableEnum::Temperature>(
          primitive_variable_gradient) = temperature_gradient;
    }
  }
};

template <typename SimulationControl>
struct VariableGradientDevice {
  template <auto VariableType, VariableGradientEnum VariableGradientType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalar(VectorType&& variable_gradient) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable_gradient(kVariableIndex * SimulationControl::kDimension +
                             VariableIndex<SimulationControl>::template get<VariableGradientType>());
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalarGradient(VectorType&& variable_gradient) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable_gradient.slice(
        Device::Slice<SimulationControl::kDimension>::seqN(kVariableIndex * SimulationControl::kDimension));
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getVectorGradient(VectorType&& variable_gradient) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return variable_gradient
        .slice(Device::Slice<SimulationControl::kDimension * SimulationControl::kDimension>::seqN(
            kVariableIndex * SimulationControl::kDimension))
        .template reshaped<SimulationControl::kDimension, SimulationControl::kDimension>();
  }

  static void convertPrimitiveFromConserved(
      const Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>& computational_variable,
      const Device::StaticVector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>&
          conserved_variable_gradient,
      Device::StaticVector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>&
          primitive_variable_gradient) {
    if constexpr (IsCompressible<SimulationControl::kEquationModel>) {
      const Real density = VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable);
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> density_gradient =
          VariableGradientDevice<SimulationControl>::template getScalarGradient<ConservedVariableEnum::Density>(
              conserved_variable_gradient);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> primitive_density_gradient =
          VariableGradientDevice<SimulationControl>::template getScalarGradient<PrimitiveVariableEnum::Density>(
              primitive_variable_gradient);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        primitive_density_gradient(m) = density_gradient(m);
      }
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> velocity =
          VariableDevice<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
              computational_variable);
      const Device::View<const Device::StaticMatrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>>
          momentum_gradient =
              VariableGradientDevice<SimulationControl>::template getVectorGradient<ConservedVariableEnum::Momentum>(
                  conserved_variable_gradient);
      Device::View<Device::StaticMatrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>>
          velocity_gradient =
              VariableGradientDevice<SimulationControl>::template getVectorGradient<PrimitiveVariableEnum::Velocity>(
                  primitive_variable_gradient);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        for (Isize n = 0; n < SimulationControl::kDimension; n++) {
          velocity_gradient(m, n) = (momentum_gradient(m, n) - density_gradient(m) * velocity(n)) / density;
        }
      }
      const Real total_energy =
          VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
              computational_variable) +
          velocity.squaredNorm() / 2.0_r;
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>>
          density_total_energy_gradient = VariableGradientDevice<SimulationControl>::template getScalarGradient<
              ConservedVariableEnum::DensityTotalEnergy>(conserved_variable_gradient);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> temperature_gradient =
          VariableGradientDevice<SimulationControl>::template getScalarGradient<PrimitiveVariableEnum::Temperature>(
              primitive_variable_gradient);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        Real velocity_gradient_dot_velocity = 0.0_r;
        for (Isize n = 0; n < SimulationControl::kDimension; n++) {
          velocity_gradient_dot_velocity += velocity_gradient(m, n) * velocity(n);
        }
        temperature_gradient(m) =
            PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
                (density_total_energy_gradient(m) - density_gradient(m) * total_energy) / density -
                velocity_gradient_dot_velocity);
      }
    } else if constexpr (IsIncompressible<SimulationControl::kEquationModel>) {
      const Real density = VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
          computational_variable);
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> density_gradient =
          VariableGradientDevice<SimulationControl>::template getScalarGradient<ConservedVariableEnum::Density>(
              conserved_variable_gradient);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> primitive_density_gradient =
          VariableGradientDevice<SimulationControl>::template getScalarGradient<PrimitiveVariableEnum::Density>(
              primitive_variable_gradient);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        primitive_density_gradient(m) = density_gradient(m);
      }
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>> velocity =
          VariableDevice<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
              computational_variable);
      const Device::View<const Device::StaticMatrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>>
          momentum_gradient =
              VariableGradientDevice<SimulationControl>::template getVectorGradient<ConservedVariableEnum::Momentum>(
                  conserved_variable_gradient);
      Device::View<Device::StaticMatrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>>
          velocity_gradient =
              VariableGradientDevice<SimulationControl>::template getVectorGradient<PrimitiveVariableEnum::Velocity>(
                  primitive_variable_gradient);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        for (Isize n = 0; n < SimulationControl::kDimension; n++) {
          velocity_gradient(m, n) = (momentum_gradient(m, n) - density_gradient(m) * velocity(n)) / density;
        }
      }
      const Device::View<const Device::StaticVector<Real, SimulationControl::kDimension>>
          density_internal_energy_gradient = VariableGradientDevice<SimulationControl>::template getScalarGradient<
              ConservedVariableEnum::DensityInternalEnergy>(conserved_variable_gradient);
      Device::View<Device::StaticVector<Real, SimulationControl::kDimension>> temperature_gradient =
          VariableGradientDevice<SimulationControl>::template getScalarGradient<PrimitiveVariableEnum::Temperature>(
              primitive_variable_gradient);
      for (Isize m = 0; m < SimulationControl::kDimension; m++) {
        temperature_gradient(m) =
            PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
                density_internal_energy_gradient(m) -
                density_gradient(m) *
                    VariableDevice<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                        computational_variable)) /
            density;
      }
    }
  }
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementVariableGradient {
  template <ViscousFluxEnum ViscousFluxType>
  static void get(const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
                  const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver,
                  Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>&
                      quadrature_node_conserved_variable_gradient,
                  const Isize element_index, const Isize quadrature_sequence) {
    if constexpr (ViscousFluxType == ViscousFluxEnum::None) {
      quadrature_node_conserved_variable_gradient.noalias() =
          volume_element_solver.variable_volume_gradient_basis_function_coefficient_(element_index) *
          volume_element_mesh.nodal_basis_function_.row(quadrature_sequence).transpose();
    } else {
      quadrature_node_conserved_variable_gradient.noalias() =
          volume_element_solver.variable_gradient_basis_function_coefficient_(element_index) *
          volume_element_mesh.nodal_basis_function_.row(quadrature_sequence).transpose();
    }
  }
};

template <typename VolumeElementTrait, typename SimulationControl>
struct VolumeElementVariableGradientDevice {
  template <ViscousFluxEnum ViscousFluxType>
  static void get(
      const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
      const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver,
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>&
          quadrature_node_conserved_variable_gradient,
      const Isize element_index, const Isize quadrature_sequence) {
    quadrature_node_conserved_variable_gradient.setZero();
    if constexpr (ViscousFluxType == ViscousFluxEnum::None) {
      const Device::View<
          const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                               VolumeElementTrait::kBasisFunctionNumber>>
          variable_volume_gradient_basis_function_coefficient =
              volume_element_solver.variable_volume_gradient_basis_function_coefficient_.view(
                  element_index, volume_element_solver.number_);
      for (Isize n = 0; n < VolumeElementTrait::kBasisFunctionNumber; n++) {
        const Real basis_value = volume_element_mesh.nodal_basis_function_(quadrature_sequence, n);
#pragma unroll
        for (Isize m = 0; m < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension; m++) {
          quadrature_node_conserved_variable_gradient(m) +=
              variable_volume_gradient_basis_function_coefficient(m, n) * basis_value;
        }
      }
    } else {
      const Device::View<
          const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                               VolumeElementTrait::kBasisFunctionNumber>>
          variable_gradient_basis_function_coefficient =
              volume_element_solver.variable_gradient_basis_function_coefficient_.view(element_index,
                                                                                       volume_element_solver.number_);
      for (Isize n = 0; n < VolumeElementTrait::kBasisFunctionNumber; n++) {
        const Real basis_value = volume_element_mesh.nodal_basis_function_(quadrature_sequence, n);
#pragma unroll
        for (Isize m = 0; m < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension; m++) {
          quadrature_node_conserved_variable_gradient(m) +=
              variable_gradient_basis_function_coefficient(m, n) * basis_value;
        }
      }
    }
  }
};

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementVariableGradient {
  template <ViscousFluxEnum ViscousFluxType>
  static void get(const Mesh<SimulationControl>& mesh, const Solver<SimulationControl>& solver,
                  Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                AdjacencyElementTrait::kQuadratureNumber>& conserved_variable_gradient,
                  const AdjacencyParent& parent) {
    dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
        parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
          const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
              mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
          const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
              solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
          if constexpr (ViscousFluxType == ViscousFluxEnum::None) {
            interpolateVolumeFaceNodes<AdjacencyElementTrait, VolumeElementTrait>(
                volume_element_mesh,
                volume_element_solver.variable_volume_gradient_basis_function_coefficient_(parent.index_),
                conserved_variable_gradient, parent.adjacency_sequence_);
          } else if constexpr (ViscousFluxType == ViscousFluxEnum::BR1) {
            interpolateVolumeFaceNodes<AdjacencyElementTrait, VolumeElementTrait>(
                volume_element_mesh, volume_element_solver.variable_gradient_basis_function_coefficient_(parent.index_),
                conserved_variable_gradient, parent.adjacency_sequence_);
          } else if constexpr (ViscousFluxType == ViscousFluxEnum::BR2) {
            const Isize node_offset =
                VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(parent.adjacency_sequence_)];
            const Eigen::Map<const Eigen::Vector<Isize, AdjacencyElementTrait::kBasisFunctionNumber>> node_index(
                VolumeElementTrait::kPerAdjacencyNodeIndex.data() + node_offset);
            const Eigen::Map<const Eigen::Matrix<Real, AdjacencyElementTrait::kQuadratureNumber,
                                                 AdjacencyElementTrait::kBasisFunctionNumber>>
                nodal_adjacency_basis_function(
                    volume_element_mesh.nodal_adjacency_basis_function_.data() +
                    VolumeElementTrait::kAdjacencyBasisValueSequence[static_cast<Usize>(parent.adjacency_sequence_)]);
            const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                AdjacencyElementTrait::kBasisFunctionNumber>
                variable_gradient_basis_function_coefficient =
                    volume_element_solver.variable_volume_gradient_basis_function_coefficient_(parent.index_)(
                        Eigen::placeholders::all, node_index) +
                    volume_element_solver.variable_interface_gradient_basis_function_coefficient_(parent.index_)(
                        Eigen::placeholders::all,
                        Eigen::seqN(node_offset, Eigen::fix<AdjacencyElementTrait::kBasisFunctionNumber>));
            conserved_variable_gradient.noalias() =
                variable_gradient_basis_function_coefficient * nodal_adjacency_basis_function.transpose();
          }
        });
  }
};

template <typename AdjacencyElementTrait, typename SimulationControl>
struct AdjacencyElementVariableGradientDevice {
  template <ViscousFluxEnum ViscousFluxType, int ElementBlock, int ThreadPerElement>
  static void loadAndInterpolate(
      const MeshDevice<SimulationControl>& mesh, const SolverDevice<SimulationControl>& solver,
      const Device::ElementWorkItem<ElementBlock, ThreadPerElement>& work_item,
      const sycl::local_accessor<Real, 1>& shared_buffer,
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>&
          quadrature_node_conserved_variable_gradient,
      const AdjacencyParent& parent, const Isize quadrature_sequence, const bool valid_quadrature) {
    Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                         AdjacencyElementTrait::kBasisFunctionNumber, ElementBlock>
        shared_gradient{shared_buffer, work_item.local_element_};
    if (work_item.isValid()) {
      dispatchAdjacencyParentVolumeElement<
          AdjacencyElementTrait, SimulationControl>(parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
        const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
            solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
        if constexpr (ViscousFluxType == ViscousFluxEnum::None) {
          const Device::View<
              const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber>>
              variable_volume_gradient_basis_function_coefficient =
                  volume_element_solver.variable_volume_gradient_basis_function_coefficient_.view(
                      parent.index_, volume_element_solver.number_);
          loadVolumeFaceNodesToShared<AdjacencyElementTrait, VolumeElementTrait>(
              variable_volume_gradient_basis_function_coefficient, work_item, parent.adjacency_sequence_,
              shared_gradient);
        } else if constexpr (ViscousFluxType == ViscousFluxEnum::BR1) {
          const Device::View<
              const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber>>
              variable_gradient_basis_function_coefficient =
                  volume_element_solver.variable_gradient_basis_function_coefficient_.view(
                      parent.index_, volume_element_solver.number_);
          loadVolumeFaceNodesToShared<AdjacencyElementTrait, VolumeElementTrait>(
              variable_gradient_basis_function_coefficient, work_item, parent.adjacency_sequence_, shared_gradient);
        } else if constexpr (ViscousFluxType == ViscousFluxEnum::BR2) {
          const Isize node_offset =
              VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(parent.adjacency_sequence_)];
          const Device::View<
              const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber>>
              variable_volume_gradient_basis_function_coefficient =
                  volume_element_solver.variable_volume_gradient_basis_function_coefficient_.view(
                      parent.index_, volume_element_solver.number_);
          const Device::View<
              const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kAllAdjacencyNodeNumber>>
              variable_interface_gradient_basis_function_coefficient =
                  volume_element_solver.variable_interface_gradient_basis_function_coefficient_.view(
                      parent.index_, volume_element_solver.number_);
          constexpr Isize kTotalCount = SimulationControl::kConservedVariableNumber * SimulationControl::kDimension *
                                        AdjacencyElementTrait::kBasisFunctionNumber;
          for (Isize index = work_item.local_thread_; index < kTotalCount; index += ThreadPerElement) {
            const Isize component = index / AdjacencyElementTrait::kBasisFunctionNumber;
            const Isize face_node = index % AdjacencyElementTrait::kBasisFunctionNumber;
            const Isize volume_node =
                VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_offset + face_node)];
            shared_gradient(component, face_node) =
                variable_volume_gradient_basis_function_coefficient(component, volume_node) +
                variable_interface_gradient_basis_function_coefficient(component, node_offset + face_node);
          }
        }
      });
    }
    work_item.barrier();
    if (valid_quadrature) {
      dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
          parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
            const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
                mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
            interpolateFaceFromShared<AdjacencyElementTrait, VolumeElementTrait>(
                volume_element_mesh, shared_gradient, quadrature_node_conserved_variable_gradient,
                parent.adjacency_sequence_, quadrature_sequence);
          });
    }
    work_item.barrier();
  }
};

template <typename SimulationControl>
struct NormalFlux {
  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalar(VectorType&& normal_flux) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return normal_flux(kVariableIndex);
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getVector(VectorType&& normal_flux) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return normal_flux(Eigen::seqN(Eigen::fix<kVariableIndex>, Eigen::fix<SimulationControl::kDimension>));
  }
};

template <typename SimulationControl>
struct NormalFluxDevice {
  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalar(VectorType&& normal_flux) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return normal_flux(kVariableIndex);
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getVector(VectorType&& normal_flux) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return normal_flux.slice(Device::Slice<SimulationControl::kDimension>::seqN(kVariableIndex));
  }
};

template <typename SimulationControl>
struct RawFlux {
  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalarDimension(VectorType&& raw_flux) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return raw_flux.col(kVariableIndex);
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getVectorDimension(VectorType&& raw_flux) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return raw_flux(Eigen::placeholders::all,
                    Eigen::seqN(Eigen::fix<kVariableIndex>, Eigen::fix<SimulationControl::kDimension>));
  }
};

template <typename SimulationControl>
struct RawFluxDevice {
  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getScalarDimension(VectorType&& raw_flux) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return raw_flux.slice(Device::Slice<SimulationControl::kDimension>::all(), Device::Slice<1>::seqN(kVariableIndex));
  }

  template <auto VariableType, typename VectorType>
  [[nodiscard]] static decltype(auto) getVectorDimension(VectorType&& raw_flux) {
    constexpr int kVariableIndex = VariableIndex<SimulationControl>::template get<VariableType>();
    return raw_flux.slice(Device::Slice<SimulationControl::kDimension>::all(),
                          Device::Slice<SimulationControl::kDimension>::seqN(kVariableIndex));
  }
};

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_VARIABLE_CONVERTOR_CPP_
