/**
 * @file TimeIntegration.cpp
 * @brief The header file of TimeIntegration.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-11-07
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_TIME_INTEGRATION_CPP_
#define SUBROSA_DG_TIME_INTEGRATION_CPP_

#include <oneapi/tbb.h>

#include <Eigen/Core>
#include <algorithm>
#include <array>
#include <cstddef>
#include <ios>
#include <sycl/sycl.hpp>

#include "Mesh/ReadControl.cpp"
#include "Solver/PhysicalModel.cpp"
#include "Solver/SolveControl.cpp"
#include "Solver/SourceTerm.cpp"
#include "Solver/VariableConvertor.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Concept.cpp"
#include "Utils/Constant.cpp"
#include "Utils/Enum.cpp"
#include "Utils/WorkGroup.cpp"

namespace SubrosaDG {

struct TimeIntegrationBase {
  int iteration_start_{0};
  int iteration_end_;
  int iteration_{0};
  Real courant_friedrichs_lewy_number_;
  Real delta_time_{0.0_r};
  Real time_start_{0.0_r};
};

template <typename SimulationControl, TimeIntegrationEnum TimeIntegrationType = SimulationControl::kTimeIntegration>
struct TimeIntegrationData;

template <typename SimulationControl>
struct TimeIntegrationData<SimulationControl, TimeIntegrationEnum::ForwardEuler> : TimeIntegrationBase {
  static constexpr int kStep = 1;
  static constexpr std::array<std::array<Real, 3>, kStep> kStepCoefficients{{{1.0_r, 0.0_r, 1.0_r}}};
  static constexpr std::array<Real, kStep> kButcherCoefficients{0.0_r};
};

template <typename SimulationControl>
struct TimeIntegrationData<SimulationControl, TimeIntegrationEnum::HeunRK2> : TimeIntegrationBase {
  static constexpr int kStep = 2;
  static constexpr std::array<std::array<Real, 3>, kStep> kStepCoefficients{
      {{1.0_r, 0.0_r, 1.0_r}, {0.5_r, 0.5_r, 0.5_r}}};
  static constexpr std::array<Real, kStep> kButcherCoefficients{0.0_r, 1.0_r};
};

template <typename SimulationControl>
struct TimeIntegrationData<SimulationControl, TimeIntegrationEnum::SSPRK3> : TimeIntegrationBase {
  static constexpr int kStep = 3;
  static constexpr std::array<std::array<Real, 3>, kStep> kStepCoefficients{
      {{1.0_r, 0.0_r, 1.0_r},
       {3.0_r / 4.0_r, 1.0_r / 4.0_r, 1.0_r / 4.0_r},
       {1.0_r / 3.0_r, 2.0_r / 3.0_r, 2.0_r / 3.0_r}}};
  static constexpr std::array<Real, kStep> kButcherCoefficients{0.0_r, 1.0_r, 0.5_r};
};

template <typename SimulationControl, TimeIntegrationEnum TimeIntegrationType>
struct TimeIntegration : TimeIntegrationData<SimulationControl, TimeIntegrationType> {
  [[nodiscard]] Real getTime(const int iteration) const {
    return this->time_start_ + static_cast<Real>(iteration - this->iteration_start_) * this->delta_time_;
  }

  [[nodiscard]] Real getStageTime(const int rk_step) const {
    return this->time_start_ + (static_cast<Real>(this->iteration_ - this->iteration_start_) +
                                TimeIntegration<SimulationControl>::kButcherCoefficients[static_cast<Usize>(rk_step)]) *
                                   this->delta_time_;
  }

  inline void readTime(Solver<SimulationControl>& solver);

  inline void computeDeltaTime(const Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver);
};

template <typename SimulationControl, TimeIntegrationEnum TimeIntegrationType>
inline void TimeIntegration<SimulationControl, TimeIntegrationType>::readTime(Solver<SimulationControl>& solver) {
  solver.raw_binary_ss_.seekg(0, std::ios::beg);
  solver.raw_binary_ss_.read(reinterpret_cast<char*>(&this->time_start_), kRealSize);
  if constexpr (SimulationControl::kInitialCondition == InitialConditionEnum::LastStep) {
    solver.raw_binary_ss_.read(reinterpret_cast<char*>(&this->delta_time_), kRealSize);
  }
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::computeVolumeElementDeltaTime(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh, const Real courant_friedrichs_lewy_number,
    Real& delta_time) {
  const Real local_delta_time = tbb::parallel_reduce(
      tbb::blocked_range<Isize>(0, this->number_), kRealMax,
      [&](const tbb::blocked_range<Isize>& range, Real min_delta_time) -> Real {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Real inverse_convective_scale = (SimulationControl::kPolynomialOrder + 1) *
                                                (SimulationControl::kPolynomialOrder + 1) /
                                                volume_element_mesh.characteristic_length_(i);
          Real max_spectral_radius = 0.0_r;
          Real max_diffusivity = 0.0_r;
          Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> quadrature_node_conserved_variable;
          Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber> quadrature_node_computational_variable;
          Eigen::Vector<Real, SimulationControl::kDimension> quadrature_node_rotation_velocity;
          for (Isize j = 0; j < VolumeElementTrait::kQuadratureNumber; j++) {
            VolumeElementVariable<VolumeElementTrait, SimulationControl>::getRotationVelocity(
                volume_element_mesh, *this, quadrature_node_rotation_velocity, i, j);
            VolumeElementVariable<VolumeElementTrait, SimulationControl>::get(volume_element_mesh, *this,
                                                                              quadrature_node_conserved_variable, i, j);
            Variable<SimulationControl>::convertComputationalFromConserved(quadrature_node_conserved_variable,
                                                                           quadrature_node_computational_variable);
            const Real sound_speed =
                PhysicalModel<SimulationControl, PhysicalModelData>::computeSoundSpeedFromDensityPressure(
                    Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
                        quadrature_node_computational_variable),
                    Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Pressure>(
                        quadrature_node_computational_variable));
            const Real spectral_radius =
                (Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
                     quadrature_node_computational_variable) -
                 quadrature_node_rotation_velocity)
                    .norm() +
                sound_speed;
            max_spectral_radius = std::max(max_spectral_radius, spectral_radius);
            if constexpr (IsNS<SimulationControl::kEquationModel>) {
              const Real density = Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::Density>(
                  quadrature_node_computational_variable);
              const Real temperature =
                  PhysicalModel<SimulationControl, PhysicalModelData>::computeTemperatureFromInternalEnergy(
                      Variable<SimulationControl>::template getScalar<ComputationalVariableEnum::InternalEnergy>(
                          quadrature_node_computational_variable));
              const Real momentum_diffusivity =
                  4.0_r / 3.0_r *
                  PhysicalModel<SimulationControl, PhysicalModelData>::computeDynamicViscosity(temperature) / density;
              // The energy variable uses e = c_v*T, so its thermal diffusion scale is kappa/(rho*c_v).
              const Real thermal_diffusivity =
                  PhysicalModel<SimulationControl, PhysicalModelData>::computeThermalConductivity(temperature) /
                  (density * ThermodynamicModel<PhysicalModelData,
                                                SimulationControl::kThermodynamicModel>::kSpecificHeatConstantVolume);
              max_diffusivity = std::max({max_diffusivity, momentum_diffusivity, thermal_diffusivity});
            }
          }
          // Kloeckner et al., arXiv:1102.3190, Eq. (2.1): dt ~ 1/(lambda*N^2/h + nu*N^4/h^2), N = p.
          const Real inverse_delta_time = max_spectral_radius * inverse_convective_scale +
                                          max_diffusivity * inverse_convective_scale * inverse_convective_scale;
          min_delta_time = std::min(min_delta_time, courant_friedrichs_lewy_number / inverse_delta_time);
        }
        return min_delta_time;
      },
      [](const Real a, const Real b) -> Real { return std::min(a, b); });
  delta_time = std::min(delta_time, local_delta_time);
}

template <typename SimulationControl, TimeIntegrationEnum TimeIntegrationType>
inline void TimeIntegration<SimulationControl, TimeIntegrationType>::computeDeltaTime(
    const Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver) {
  this->delta_time_ = kRealMax;
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
        solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
        mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.computeVolumeElementDeltaTime(volume_element_mesh, this->courant_friedrichs_lewy_number_,
                                                        this->delta_time_);
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::copyVolumeElementBasisFunctionCoefficient() {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      this->variable_basis_function_coefficient_last_(i).noalias() = this->variable_basis_function_coefficient_(i);
    }
  });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::copyBasisFunctionCoefficient() {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    volume_element_solver.copyVolumeElementBasisFunctionCoefficient();
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void
VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::copyVolumeElementBasisFunctionCoefficient() {
  if (this->number_ == 0) {
    return;
  }
  const std::size_t copy_bytes = static_cast<std::size_t>(this->number_) * SimulationControl::kConservedVariableNumber *
                                 VolumeElementTrait::kBasisFunctionNumber * sizeof(Real);
  queue.memcpy(this->variable_basis_function_coefficient_last_.data(),
               this->variable_basis_function_coefficient_.data(), copy_bytes);
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::copyBasisFunctionCoefficient() {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    volume_element_solver.copyVolumeElementBasisFunctionCoefficient();
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
template <bool IsSubtract, int ComponentCount>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::addAdjacencyQuadratureProjection(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
    const Eigen::Matrix<Real, ComponentCount, VolumeElementTrait::kAllAdjacencyQuadratureNumber>& adjacency_quadrature,
    Eigen::Matrix<Real, ComponentCount, VolumeElementTrait::kBasisFunctionNumber>& residual) const {
  static_for<VolumeElementTrait::kAdjacencyNumber>([&]<Usize I> {
    const Eigen::Map<const Eigen::Matrix<Real, VolumeElementTrait::kPerAdjacencyQuadratureNumber[I],
                                         VolumeElementTrait::kPerAdjacencyNodeNumber[I]>>
        nodal_adjacency_basis_function(volume_element_mesh.nodal_adjacency_basis_function_.data() +
                                       VolumeElementTrait::kAdjacencyBasisValueSequence[I]);
    Eigen::Matrix<Real, ComponentCount, VolumeElementTrait::kPerAdjacencyNodeNumber[I]> projection;
    projection.noalias() =
        adjacency_quadrature(Eigen::placeholders::all,
                             Eigen::seqN(Eigen::fix<VolumeElementTrait::kAdjacencyQuadratureSequence[I]>,
                                         Eigen::fix<VolumeElementTrait::kPerAdjacencyQuadratureNumber[I]>)) *
        nodal_adjacency_basis_function;
    for (Isize a = 0; a < VolumeElementTrait::kPerAdjacencyNodeNumber[I]; a++) {
      const Isize n = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(
          VolumeElementTrait::kAdjacencyNodeSequence[I] + a)];
      if constexpr (IsSubtract) {
        residual.col(n) -= projection.col(a);
      } else {
        residual.col(n) += projection.col(a);
      }
    }
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::updateVolumeElementBasisFunctionCoefficient(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
    const TimeIntegration<SimulationControl>& time_integration, const int rk_step) {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>&
          variable_residual = this->variable_residual_(i);
      this->template addAdjacencyQuadratureProjection<true>(volume_element_mesh,
                                                            this->variable_adjacency_quadrature_(i), variable_residual);
      if constexpr (SimulationControl::kSourceTerm != SourceTermEnum::None) {
        variable_residual.noalias() += this->variable_source_quadrature_(i) * volume_element_mesh.nodal_basis_function_;
      }
      // NOTE: Here we split the calculation to trigger eigen's noalias to avoid intermediate variables.
      this->variable_basis_function_coefficient_(i) *=
          TimeIntegration<SimulationControl>::kStepCoefficients[static_cast<Usize>(rk_step)][1];
      this->variable_basis_function_coefficient_(i).noalias() +=
          TimeIntegration<SimulationControl>::kStepCoefficients[static_cast<Usize>(rk_step)][0] *
          this->variable_basis_function_coefficient_last_(i);
      this->variable_basis_function_coefficient_(i).noalias() +=
          TimeIntegration<SimulationControl>::kStepCoefficients[static_cast<Usize>(rk_step)][2] *
          time_integration.delta_time_ * variable_residual * volume_element_mesh.local_mass_matrix_inverse_(i);
    }
  });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::updateBasisFunctionCoefficient(
    const Mesh<SimulationControl>& mesh, const TimeIntegration<SimulationControl>& time_integration,
    const int rk_step) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
        mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.updateVolumeElementBasisFunctionCoefficient(volume_element_mesh, time_integration, rk_step);
  });
}

template <typename Scalar, int BasisFunctionNumber, int BatchSize, int ElementBlock>
inline void multiplySharedResidualByMassInverse(
    const Device::SharedMatrix<Scalar, BatchSize, BasisFunctionNumber, ElementBlock>& shared_residual,
    const Device::MatrixView<const Scalar, BasisFunctionNumber, BasisFunctionNumber> local_mass_matrix_inverse,
    const Isize basis_index, Device::StaticVector<Scalar, BatchSize>& result) {
  result.setZero();
  for (Isize row_index = 0; row_index < BasisFunctionNumber; row_index++) {
    const Scalar mass_inverse = local_mass_matrix_inverse(row_index, basis_index);
#pragma unroll
    for (Isize local_component = 0; local_component < BatchSize; local_component++) {
      result(local_component) += shared_residual(local_component, row_index) * mass_inverse;
    }
  }
}

template <typename VolumeElementTrait, bool IsSubtract, int ComponentCount, int BatchSize, int ElementBlock,
          int ThreadPerElement>
inline void addAdjacencyQuadratureProjectionToShared(
    const Device::ElementWorkItem<ElementBlock, ThreadPerElement>& work_item, const Isize element_number,
    const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
        nodal_adjacency_basis_function,
    const Device::ArrayView<const Real, ComponentCount, VolumeElementTrait::kAllAdjacencyQuadratureNumber>
        adjacency_quadrature_array,
    const Isize component_base,
    Device::SharedMatrix<Real, BatchSize, VolumeElementTrait::kBasisFunctionNumber, ElementBlock>& shared_residual) {
  for (Usize face = 0; face < VolumeElementTrait::kAdjacencyNumber; face++) {
    const Isize quadrature_start = VolumeElementTrait::kAdjacencyQuadratureSequence[face];
    const Isize quadrature_number = VolumeElementTrait::kPerAdjacencyQuadratureNumber[face];
    const Isize basis_start = VolumeElementTrait::kAdjacencyBasisValueSequence[face];
    const Isize node_start = VolumeElementTrait::kAdjacencyNodeSequence[face];
    const Isize node_number = VolumeElementTrait::kPerAdjacencyNodeNumber[face];
    if (work_item.isValid()) {
      const Device::MatrixView<const Real, ComponentCount, VolumeElementTrait::kAllAdjacencyQuadratureNumber>
          adjacency_quadrature = adjacency_quadrature_array.view(work_item.element_index_, element_number);
      for (Isize face_node = work_item.local_thread_; face_node < node_number; face_node += ThreadPerElement) {
        const Isize basis_index =
            VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_start + face_node)];
        const Isize value_start = basis_start + face_node * quadrature_number;
        Device::StaticVector<Real, BatchSize> face_sums;
        face_sums.setZero();
        for (Isize quadrature_index = 0; quadrature_index < quadrature_number; quadrature_index++) {
          const Real basis_value = nodal_adjacency_basis_function(value_start + quadrature_index);
#pragma unroll
          for (Isize local_component = 0; local_component < BatchSize; local_component++) {
            face_sums(local_component) +=
                adjacency_quadrature(component_base + local_component, quadrature_start + quadrature_index) *
                basis_value;
          }
        }
#pragma unroll
        for (Isize local_component = 0; local_component < BatchSize; local_component++) {
          if constexpr (IsSubtract) {
            shared_residual(local_component, basis_index) -= face_sums(local_component);
          } else {
            shared_residual(local_component, basis_index) += face_sums(local_component);
          }
        }
      }
    }
    work_item.barrier();
  }
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void
VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementBasisFunctionCoefficient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
    const TimeIntegration<SimulationControl>& time_integration, const int rk_step) {
  if (this->number_ == 0) {
    return;
  }
  using WorkGroup =
      Device::VolumeWorkGroup<VolumeElementTrait::kBasisFunctionNumber, SimulationControl::kConservedVariableNumber>;
  using SharedResidual = Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber,
                                              VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize element_number = this->number_;
  const Real coeff_last = TimeIntegration<SimulationControl>::kStepCoefficients[static_cast<Usize>(rk_step)][0];
  const Real coeff_current = TimeIntegration<SimulationControl>::kStepCoefficients[static_cast<Usize>(rk_step)][1];
  const Real coeff_rhs = TimeIntegration<SimulationControl>::kStepCoefficients[static_cast<Usize>(rk_step)][2];
  const Real delta_time = time_integration.delta_time_;
  const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
      nodal_adjacency_basis_function = volume_element_mesh.nodal_adjacency_basis_function_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      local_mass_matrix_inverse_array = volume_element_mesh.local_mass_matrix_inverse_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_residual_array = this->variable_residual_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber,
                          VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_adjacency_quadrature_array = this->variable_adjacency_quadrature_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_array = this->variable_basis_function_coefficient_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_last_array = this->variable_basis_function_coefficient_last_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_residual_buffer{sycl::range<1>{SharedResidual::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedResidual shared_residual{shared_residual_buffer, work_item.local_element_};
      if (work_item.isValid()) {
        const Device::MatrixView<const Real, SimulationControl::kConservedVariableNumber,
                                 VolumeElementTrait::kBasisFunctionNumber>
            variable_residual = variable_residual_array.view(work_item.element_index_, element_number);
        for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
             basis_index += WorkGroup::kThreadPerElement) {
          for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
            shared_residual(component, basis_index) = variable_residual(component, basis_index);
          }
        }
      }
      work_item.barrier();
      addAdjacencyQuadratureProjectionToShared<VolumeElementTrait, true>(
          work_item, element_number, nodal_adjacency_basis_function, variable_adjacency_quadrature_array, 0,
          shared_residual);
      if (work_item.isValid()) {
        const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber,
                                 VolumeElementTrait::kBasisFunctionNumber>
            variable_residual = variable_residual_array.view(work_item.element_index_, element_number);
        const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber,
                                 VolumeElementTrait::kBasisFunctionNumber>
            variable_basis_function_coefficient =
                variable_basis_function_coefficient_array.view(work_item.element_index_, element_number);
        const Device::MatrixView<const Real, SimulationControl::kConservedVariableNumber,
                                 VolumeElementTrait::kBasisFunctionNumber>
            variable_basis_function_coefficient_last =
                variable_basis_function_coefficient_last_array.view(work_item.element_index_, element_number);
        const Device::MatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                 VolumeElementTrait::kBasisFunctionNumber>
            local_mass_matrix_inverse = local_mass_matrix_inverse_array.view(work_item.element_index_, element_number);
        for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
             basis_index += WorkGroup::kThreadPerElement) {
          for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
            variable_residual(component, basis_index) = shared_residual(component, basis_index);
          }
          Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> mass_sums;
          multiplySharedResidualByMassInverse(shared_residual, local_mass_matrix_inverse, basis_index, mass_sums);
          for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
            Real updated = variable_basis_function_coefficient(component, basis_index) * coeff_current;
            updated += coeff_last * variable_basis_function_coefficient_last(component, basis_index);
            updated += coeff_rhs * delta_time * mass_sums(component);
            variable_basis_function_coefficient(component, basis_index) = updated;
          }
        }
      }
    });
  });
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::updateBasisFunctionCoefficient(
    const MeshDevice<SimulationControl>& mesh, const TimeIntegration<SimulationControl>& time_integration,
    const int rk_step) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
        mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.updateVolumeElementBasisFunctionCoefficient(volume_element_mesh, time_integration, rk_step);
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void
VolumeElementSolver<VolumeElementTrait, SimulationControl>::updateVolumeElementGradientBasisFunctionCoefficient(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh) {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      const Eigen::Matrix<Real, VolumeElementTrait::kBasisFunctionNumber, VolumeElementTrait::kBasisFunctionNumber>&
          mass_inverse = volume_element_mesh.local_mass_matrix_inverse_(i);
      // Project and lift while the residual is local to the element.
      Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                    VolumeElementTrait::kBasisFunctionNumber>
          variable_gradient_residual;
      variable_gradient_residual = -this->variable_volume_gradient_residual_(i);
      this->template addAdjacencyQuadratureProjection<false>(
          volume_element_mesh, this->variable_volume_gradient_adjacency_quadrature_(i), variable_gradient_residual);
      this->variable_volume_gradient_basis_function_coefficient_(i).noalias() =
          variable_gradient_residual * mass_inverse;
      if constexpr (IsNS<SimulationControl::kEquationModel>) {
        this->variable_gradient_basis_function_coefficient_(i).noalias() =
            this->variable_volume_gradient_basis_function_coefficient_(i);
        if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
          variable_gradient_residual.setZero();
          this->template addAdjacencyQuadratureProjection<false>(
              volume_element_mesh, this->variable_interface_gradient_adjacency_quadrature_(i),
              variable_gradient_residual);
          this->variable_interface_gradient_basis_function_coefficient_(i).noalias() =
              variable_gradient_residual * mass_inverse;
          this->variable_gradient_basis_function_coefficient_(i).noalias() +=
              this->variable_interface_gradient_basis_function_coefficient_(i);
        } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
          static_for<VolumeElementTrait::kAdjacencyNumber>([&]<Usize I> {
            const Eigen::Map<const Eigen::Matrix<Real, VolumeElementTrait::kPerAdjacencyQuadratureNumber[I],
                                                 VolumeElementTrait::kPerAdjacencyNodeNumber[I]>>
                nodal_adjacency_basis_function(volume_element_mesh.nodal_adjacency_basis_function_.data() +
                                               VolumeElementTrait::kAdjacencyBasisValueSequence[I]);
            Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kPerAdjacencyNodeNumber[I]>
                projection;
            projection.noalias() = this->variable_interface_gradient_adjacency_quadrature_(i)(
                                       Eigen::placeholders::all,
                                       Eigen::seqN(Eigen::fix<VolumeElementTrait::kAdjacencyQuadratureSequence[I]>,
                                                   Eigen::fix<VolumeElementTrait::kPerAdjacencyQuadratureNumber[I]>)) *
                                   nodal_adjacency_basis_function;
            const Eigen::Map<const Eigen::Vector<Isize, VolumeElementTrait::kPerAdjacencyNodeNumber[I]>> node_index(
                VolumeElementTrait::kPerAdjacencyNodeIndex.data() + VolumeElementTrait::kAdjacencyNodeSequence[I]);
            Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
                face_lifting;
            face_lifting.noalias() = projection * mass_inverse(node_index, Eigen::placeholders::all);
            this->variable_interface_gradient_basis_function_coefficient_(i)(
                Eigen::placeholders::all, Eigen::seqN(Eigen::fix<VolumeElementTrait::kAdjacencyNodeSequence[I]>,
                                                      Eigen::fix<VolumeElementTrait::kPerAdjacencyNodeNumber[I]>)) =
                face_lifting(Eigen::placeholders::all, node_index);
            this->variable_gradient_basis_function_coefficient_(i) += face_lifting;
          });
        }
      }
    }
  });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::updateGradientBasisFunctionCoefficient(const Mesh<SimulationControl>& mesh) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
        mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.updateVolumeElementGradientBasisFunctionCoefficient(volume_element_mesh);
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementBaseGradient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh) {
  if (this->number_ == 0) {
    return;
  }
  using WorkGroup =
      Device::VolumeWorkGroup<VolumeElementTrait::kBasisFunctionNumber,
                              SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>;
  constexpr Isize kBatchSize =
      Device::getGradientBatchSize<SimulationControl::kConservedVariableNumber, SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>();
  using SharedResidual =
      Device::SharedMatrix<Real, kBatchSize, VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize element_number = this->number_;
  const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
      nodal_adjacency_basis_function = volume_element_mesh.nodal_adjacency_basis_function_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      local_mass_matrix_inverse_array = volume_element_mesh.local_mass_matrix_inverse_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_residual_array = this->variable_volume_gradient_residual_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_volume_gradient_adjacency_quadrature_array = this->variable_volume_gradient_adjacency_quadrature_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_basis_function_coefficient_array =
          this->variable_volume_gradient_basis_function_coefficient_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_residual_buffer{sycl::range<1>{SharedResidual::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedResidual shared_residual{shared_residual_buffer, work_item.local_element_};
      for (Isize component_base = 0;
           component_base < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
           component_base += kBatchSize) {
        if (work_item.isValid()) {
          const Device::MatrixView<const Real,
                                   SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber>
              volume_gradient_residual =
                  variable_volume_gradient_residual_array.view(work_item.element_index_, element_number);
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              shared_residual(local_component, basis_index) =
                  -volume_gradient_residual(component_base + local_component, basis_index);
            }
          }
        }
        work_item.barrier();
        addAdjacencyQuadratureProjectionToShared<VolumeElementTrait, false>(
            work_item, element_number, nodal_adjacency_basis_function,
            variable_volume_gradient_adjacency_quadrature_array, component_base, shared_residual);
        if (work_item.isValid()) {
          const Device::MatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                   VolumeElementTrait::kBasisFunctionNumber>
              local_mass_matrix_inverse =
                  local_mass_matrix_inverse_array.view(work_item.element_index_, element_number);
          const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber>
              variable_volume_gradient_basis_function_coefficient =
                  variable_volume_gradient_basis_function_coefficient_array.view(work_item.element_index_,
                                                                                 element_number);
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
            Device::StaticVector<Real, kBatchSize> mass_sums;
            multiplySharedResidualByMassInverse(shared_residual, local_mass_matrix_inverse, basis_index, mass_sums);
#pragma unroll
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              variable_volume_gradient_basis_function_coefficient(component_base + local_component, basis_index) =
                  mass_sums(local_component);
            }
          }
        }
        if (component_base + kBatchSize < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension) {
          work_item.barrier();
        }
      }
    });
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementBR1Gradient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh) {
  if (this->number_ == 0) {
    return;
  }
  using WorkGroup =
      Device::VolumeWorkGroup<VolumeElementTrait::kBasisFunctionNumber,
                              SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>;
  constexpr Isize kBatchSize =
      Device::getGradientBatchSize<SimulationControl::kConservedVariableNumber, SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>();
  using SharedResidual =
      Device::SharedMatrix<Real, kBatchSize, VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize element_number = this->number_;
  const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
      nodal_adjacency_basis_function = volume_element_mesh.nodal_adjacency_basis_function_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      local_mass_matrix_inverse_array = volume_element_mesh.local_mass_matrix_inverse_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_interface_gradient_adjacency_quadrature_array =
          this->variable_interface_gradient_adjacency_quadrature_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_basis_function_coefficient_array =
          this->variable_volume_gradient_basis_function_coefficient_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_interface_gradient_basis_function_coefficient_array =
          this->variable_interface_gradient_basis_function_coefficient_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_gradient_basis_function_coefficient_array = this->variable_gradient_basis_function_coefficient_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_residual_buffer{sycl::range<1>{SharedResidual::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedResidual shared_residual{shared_residual_buffer, work_item.local_element_};
      for (Isize component_base = 0;
           component_base < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
           component_base += kBatchSize) {
        if (work_item.isValid()) {
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              shared_residual(local_component, basis_index) = 0.0_r;
            }
          }
        }
        work_item.barrier();
        addAdjacencyQuadratureProjectionToShared<VolumeElementTrait, false>(
            work_item, element_number, nodal_adjacency_basis_function,
            variable_interface_gradient_adjacency_quadrature_array, component_base, shared_residual);
        if (work_item.isValid()) {
          const Device::MatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                   VolumeElementTrait::kBasisFunctionNumber>
              local_mass_matrix_inverse =
                  local_mass_matrix_inverse_array.view(work_item.element_index_, element_number);
          const Device::MatrixView<const Real,
                                   SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber>
              variable_volume_gradient_basis_function_coefficient =
                  variable_volume_gradient_basis_function_coefficient_array.view(work_item.element_index_,
                                                                                 element_number);
          const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber>
              variable_interface_gradient_basis_function_coefficient =
                  variable_interface_gradient_basis_function_coefficient_array.view(work_item.element_index_,
                                                                                    element_number);
          const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber>
              variable_gradient_basis_function_coefficient =
                  variable_gradient_basis_function_coefficient_array.view(work_item.element_index_, element_number);
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
            Device::StaticVector<Real, kBatchSize> mass_sums;
            multiplySharedResidualByMassInverse(shared_residual, local_mass_matrix_inverse, basis_index, mass_sums);
#pragma unroll
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              const Isize component = component_base + local_component;
              variable_interface_gradient_basis_function_coefficient(component, basis_index) =
                  mass_sums(local_component);
              variable_gradient_basis_function_coefficient(component, basis_index) =
                  variable_volume_gradient_basis_function_coefficient(component, basis_index) +
                  mass_sums(local_component);
            }
          }
        }
        if (component_base + kBatchSize < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension) {
          work_item.barrier();
        }
      }
    });
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementBR2Gradient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh) {
  if (this->number_ == 0) {
    return;
  }
  using WorkGroup = Device::VolumeWorkGroup<VolumeElementTrait::kBasisFunctionNumber,
                                            SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                            VolumeElementTrait::kMaxAdjacencyNodeNumber>;
  constexpr Isize kBatchSize =
      Device::getGradientBatchSize<SimulationControl::kConservedVariableNumber, SimulationControl::kDimension,
                                   VolumeElementTrait::kMaxAdjacencyNodeNumber, WorkGroup::kElementBlock>();
  using SharedFaceProjection =
      Device::SharedMatrix<Real, kBatchSize, VolumeElementTrait::kMaxAdjacencyNodeNumber, WorkGroup::kElementBlock>;
  const Isize element_number = this->number_;
  const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
      nodal_adjacency_basis_function = volume_element_mesh.nodal_adjacency_basis_function_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      local_mass_matrix_inverse_array = volume_element_mesh.local_mass_matrix_inverse_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kAllAdjacencyQuadratureNumber>
      variable_interface_gradient_adjacency_quadrature_array =
          this->variable_interface_gradient_adjacency_quadrature_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_basis_function_coefficient_array =
          this->variable_volume_gradient_basis_function_coefficient_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kAllAdjacencyNodeNumber>
      variable_interface_gradient_basis_function_coefficient_array =
          this->variable_interface_gradient_basis_function_coefficient_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_gradient_basis_function_coefficient_array = this->variable_gradient_basis_function_coefficient_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_face_buffer{sycl::range<1>{SharedFaceProjection::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedFaceProjection shared_face_projection{shared_face_buffer, work_item.local_element_};
      for (Isize component_base = 0;
           component_base < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
           component_base += kBatchSize) {
        for (Usize face = 0; face < VolumeElementTrait::kAdjacencyNumber; face++) {
          const Isize quadrature_start = VolumeElementTrait::kAdjacencyQuadratureSequence[face];
          const Isize quadrature_number = VolumeElementTrait::kPerAdjacencyQuadratureNumber[face];
          const Isize basis_start = VolumeElementTrait::kAdjacencyBasisValueSequence[face];
          const Isize node_start = VolumeElementTrait::kAdjacencyNodeSequence[face];
          const Isize node_number = VolumeElementTrait::kPerAdjacencyNodeNumber[face];
          if (work_item.isValid()) {
            const Device::MatrixView<const Real,
                                     SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                     VolumeElementTrait::kAllAdjacencyQuadratureNumber>
                variable_interface_gradient_adjacency_quadrature =
                    variable_interface_gradient_adjacency_quadrature_array.view(work_item.element_index_,
                                                                                element_number);
            const Isize total_entries = kBatchSize * node_number;
            for (Isize entry = work_item.local_thread_; entry < total_entries; entry += WorkGroup::kThreadPerElement) {
              const Isize local_component = entry / node_number;
              const Isize face_node = entry % node_number;
              const Isize value_start = basis_start + face_node * quadrature_number;
              Real face_sum = 0.0_r;
              for (Isize quadrature_index = 0; quadrature_index < quadrature_number; quadrature_index++) {
                face_sum += variable_interface_gradient_adjacency_quadrature(component_base + local_component,
                                                                             quadrature_start + quadrature_index) *
                            nodal_adjacency_basis_function(value_start + quadrature_index);
              }
              shared_face_projection(local_component, face_node) = face_sum;
            }
          }
          work_item.barrier();
          if (work_item.isValid()) {
            const Device::MatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                     VolumeElementTrait::kBasisFunctionNumber>
                local_mass_matrix_inverse =
                    local_mass_matrix_inverse_array.view(work_item.element_index_, element_number);
            const Device::MatrixView<const Real,
                                     SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                     VolumeElementTrait::kBasisFunctionNumber>
                variable_volume_gradient_basis_function_coefficient =
                    variable_volume_gradient_basis_function_coefficient_array.view(work_item.element_index_,
                                                                                   element_number);
            const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                     VolumeElementTrait::kAllAdjacencyNodeNumber>
                variable_interface_gradient_basis_function_coefficient =
                    variable_interface_gradient_basis_function_coefficient_array.view(work_item.element_index_,
                                                                                      element_number);
            const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                     VolumeElementTrait::kBasisFunctionNumber>
                variable_gradient_basis_function_coefficient =
                    variable_gradient_basis_function_coefficient_array.view(work_item.element_index_, element_number);
            for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
                 basis_index += WorkGroup::kThreadPerElement) {
              Device::StaticVector<Real, kBatchSize> lift_sums;
              lift_sums.setZero();
              for (Isize face_node = 0; face_node < node_number; face_node++) {
                const Isize row_index =
                    VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_start + face_node)];
                const Real mass_inverse = local_mass_matrix_inverse(row_index, basis_index);
#pragma unroll
                for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
                  lift_sums(local_component) += shared_face_projection(local_component, face_node) * mass_inverse;
                }
              }
              const Isize face_node = VolumeElementTrait::kVolumeToAdjacencyNodeIndex[static_cast<Usize>(
                  static_cast<Isize>(face) * VolumeElementTrait::kBasisFunctionNumber + basis_index)];
              if (face_node >= 0) {
                const Isize trace_column = node_start + face_node;
#pragma unroll
                for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
                  variable_interface_gradient_basis_function_coefficient(component_base + local_component,
                                                                         trace_column) = lift_sums(local_component);
                }
              }
              if (face == 0) {
#pragma unroll
                for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
                  const Isize component = component_base + local_component;
                  variable_gradient_basis_function_coefficient(component, basis_index) =
                      variable_volume_gradient_basis_function_coefficient(component, basis_index) +
                      lift_sums(local_component);
                }
              } else {
#pragma unroll
                for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
                  variable_gradient_basis_function_coefficient(component_base + local_component, basis_index) +=
                      lift_sums(local_component);
                }
              }
            }
          }
          if (face + 1 < VolumeElementTrait::kAdjacencyNumber) {
            work_item.barrier();
          }
        }
        if (component_base + kBatchSize < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension) {
          work_item.barrier();
        }
      }
    });
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void
VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementGradientBasisFunctionCoefficient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh) {
  if (this->number_ == 0) {
    return;
  }
  this->updateVolumeElementBaseGradient(volume_element_mesh);
  if constexpr (IsNS<SimulationControl::kEquationModel>) {
    if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
      this->updateVolumeElementBR1Gradient(volume_element_mesh);
    } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
      this->updateVolumeElementBR2Gradient(volume_element_mesh);
    }
  }
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::updateGradientBasisFunctionCoefficient(
    const MeshDevice<SimulationControl>& mesh) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
        mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.updateVolumeElementGradientBasisFunctionCoefficient(volume_element_mesh);
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::computeVolumeElementMeanAbsoluteResidual(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
    Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& residual) {
  const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> zero_residual =
      Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>::Zero();
  residual += tbb::parallel_reduce(
      tbb::blocked_range<Isize>(0, this->number_), zero_residual,
      [&](const tbb::blocked_range<Isize>& range, Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> sum)
          -> Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber,
                              VolumeElementTrait::kBasisFunctionNumber>
              derivative = this->variable_residual_(i) * volume_element_mesh.local_mass_matrix_inverse_(i);
          const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kQuadratureNumber>
              quadrature_node_residual = derivative * volume_element_mesh.nodal_basis_function_.transpose();
          const Eigen::Vector<Real, VolumeElementTrait::kQuadratureNumber>& weights =
              volume_element_mesh.jacobian_determinant_multiply_weight_(i);
          sum.noalias() += (quadrature_node_residual.cwiseAbs() * weights) / weights.sum();
        }
        return sum;
      },
      [](const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& a,
         const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>& b)
          -> Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> { return a + b; });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::computeMeanAbsoluteResidual(const Mesh<SimulationControl>& mesh) {
  this->residual_.setZero();
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
        mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.computeVolumeElementMeanAbsoluteResidual(volume_element_mesh, this->residual_);
  });
  this->residual_ = this->residual_ / static_cast<Real>(mesh.volume_element_number_);
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::computeVolumeElementMeanAbsoluteResidual(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
    Device::Vector<Real, SimulationControl::kConservedVariableNumber>& residual) {
  if (this->number_ == 0) {
    return;
  }
  using WorkGroup =
      Device::VolumeWorkGroup<VolumeElementTrait::kBasisFunctionNumber, SimulationControl::kConservedVariableNumber>;
  constexpr Isize kColumnsPerThread = WorkGroup::getColumnsPerThread(VolumeElementTrait::kBasisFunctionNumber);
  using SharedDerivative = Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber,
                                                VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  using SharedReduction = Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber + 1,
                                               WorkGroup::kThreadPerElement, WorkGroup::kElementBlock>;
  constexpr Usize kSharedBufferSize = std::max(SharedDerivative::kBufferSize, SharedReduction::kBufferSize);
  const Isize element_number = this->number_;
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_residual_array = this->variable_residual_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      local_mass_matrix_inverse_array = volume_element_mesh.local_mass_matrix_inverse_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kQuadratureNumber> weights_array =
      volume_element_mesh.jacobian_determinant_multiply_weight_.view();
  const Device::DenseMatrixView<const Real, VolumeElementTrait::kQuadratureNumber,
                                VolumeElementTrait::kBasisFunctionNumber>
      nodal_basis_function = volume_element_mesh.nodal_basis_function_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_buffer{sycl::range<1>{kSharedBufferSize}, cgh};
    cgh.parallel_for(
        WorkGroup::getNdRange(element_number),
        sycl::reduction(sycl::span<Real, SimulationControl::kConservedVariableNumber>(
                            residual.data(), SimulationControl::kConservedVariableNumber),
                        sycl::plus<Real>{}),
        [=](sycl::nd_item<1> index, auto& sum) -> void {
          const typename WorkGroup::WorkItem work_item{index, element_number};
          SharedDerivative shared_matrix{shared_buffer, work_item.local_element_};
          if (work_item.isValid()) {
            const Device::MatrixView<const Real, SimulationControl::kConservedVariableNumber,
                                     VolumeElementTrait::kBasisFunctionNumber>
                variable_residual = variable_residual_array.view(work_item.element_index_, element_number);
            for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
                 basis_index += WorkGroup::kThreadPerElement) {
              for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
                shared_matrix(component, basis_index) = variable_residual(component, basis_index);
              }
            }
          }
          work_item.barrier();
          Device::StaticMatrix<Real, SimulationControl::kConservedVariableNumber, kColumnsPerThread> derivative_columns;
          if (work_item.isValid()) {
            const Device::MatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                     VolumeElementTrait::kBasisFunctionNumber>
                local_mass_matrix_inverse =
                    local_mass_matrix_inverse_array.view(work_item.element_index_, element_number);
#pragma unroll
            for (Isize column_index = 0; column_index < kColumnsPerThread; column_index++) {
              const Isize basis_index = work_item.local_thread_ + column_index * WorkGroup::kThreadPerElement;
              if (basis_index < VolumeElementTrait::kBasisFunctionNumber) {
                Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> mass_sums;
                multiplySharedResidualByMassInverse(shared_matrix, local_mass_matrix_inverse, basis_index, mass_sums);
#pragma unroll
                for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
                  derivative_columns(component, column_index) = mass_sums(component);
                }
              }
            }
          }
          work_item.barrier();
          if (work_item.isValid()) {
#pragma unroll
            for (Isize column_index = 0; column_index < kColumnsPerThread; column_index++) {
              const Isize basis_index = work_item.local_thread_ + column_index * WorkGroup::kThreadPerElement;
              if (basis_index < VolumeElementTrait::kBasisFunctionNumber) {
#pragma unroll
                for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
                  shared_matrix(component, basis_index) = derivative_columns(component, column_index);
                }
              }
            }
          }
          work_item.barrier();
          Real local_volume = 0.0_r;
          Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> local_integral;
          local_integral.setZero();
          if (work_item.isValid()) {
            const Device::VectorView<const Real, VolumeElementTrait::kQuadratureNumber> weights =
                weights_array.view(work_item.element_index_, element_number);
            for (Isize q = work_item.local_thread_; q < VolumeElementTrait::kQuadratureNumber;
                 q += WorkGroup::kThreadPerElement) {
              const Real weight = weights(q);
              local_volume += weight;
              Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> values;
              values.setZero();
              for (Isize k = 0; k < VolumeElementTrait::kBasisFunctionNumber; k++) {
                const Real basis_value = nodal_basis_function(q, k);
#pragma unroll
                for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
                  values(m) += shared_matrix(m, k) * basis_value;
                }
              }
#pragma unroll
              for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
                local_integral(m) += weight * sycl::fabs(values(m));
              }
            }
          }
          work_item.barrier();
          SharedReduction shared_reduction{shared_buffer, work_item.local_element_};
          if (work_item.isValid()) {
#pragma unroll
            for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
              shared_reduction(component, work_item.local_thread_) = local_integral(component);
            }
            shared_reduction(SimulationControl::kConservedVariableNumber, work_item.local_thread_) = local_volume;
          }
          work_item.barrier();
          for (Isize stride = WorkGroup::kThreadPerElement / 2; stride > 0; stride /= 2) {
            if (work_item.isValid() && work_item.local_thread_ < stride) {
#pragma unroll
              for (Isize row = 0; row < SimulationControl::kConservedVariableNumber + 1; row++) {
                shared_reduction(row, work_item.local_thread_) +=
                    shared_reduction(row, work_item.local_thread_ + stride);
              }
            }
            if (stride > 1) {
              work_item.barrier();
            }
          }
          if (work_item.isValid() && work_item.local_thread_ == 0) {
            const Real element_volume = shared_reduction(SimulationControl::kConservedVariableNumber, 0);
#pragma unroll
            for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
              sum[static_cast<Usize>(component)].combine(shared_reduction(component, 0) / element_volume);
            }
          }
        });
  });
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::computeMeanAbsoluteResidual(const MeshDevice<SimulationControl>& mesh,
                                                                         Solver<SimulationControl>& solver) {
  queue.fill(this->residual_.data(), 0.0_r, static_cast<std::size_t>(SimulationControl::kConservedVariableNumber));
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
        mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.computeVolumeElementMeanAbsoluteResidual(volume_element_mesh, this->residual_);
  });
  Utils::transferToHost(this->residual_, solver.residual_);
  solver.residual_ = solver.residual_ / static_cast<Real>(mesh.volume_element_number_);
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::transferVolumeElementCoefficientToHost(
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver) {
  if (this->number_ == 0) {
    return;
  }
  Utils::transferToHost(this->variable_basis_function_coefficient_,
                        volume_element_solver.variable_basis_function_coefficient_);
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::transferCoefficientToHost(Solver<SimulationControl>& solver) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver_device =
        this->*getVolumeElement<VolumeElementTrait>();
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
        solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver_device.transferVolumeElementCoefficientToHost(volume_element_solver);
  });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::stepSolver(Mesh<SimulationControl>& mesh,
                                                  const SourceTerm<SimulationControl>& source_term,
                                                  const TimeIntegration<SimulationControl>& time_integration) {
  this->copyBasisFunctionCoefficient();
  for (int i = 0; i < TimeIntegration<SimulationControl>::kStep; i++) {
    const Real stage_time = time_integration.getStageTime(i);
    this->rotateMesh(mesh, stage_time);
    if constexpr (SimulationControl::kBoundaryTime == BoundaryTimeEnum::TimeVarying) {
      this->updateBoundaryVariable(mesh, stage_time);
    }
    this->updateInterfaceVariable(mesh);
    this->computeVolumeGradientQuadrature(mesh);
    this->computeAdjacencyGradientQuadrature(mesh);
    this->updateGradientBasisFunctionCoefficient(mesh);
    if constexpr (IsNS<SimulationControl::kEquationModel>) {
      this->updateInterfaceVariableGradient(mesh);
    }
    this->computeVolumeQuadrature(mesh, source_term);
    this->computeAdjacencyQuadrature(mesh);
    this->updateBasisFunctionCoefficient(mesh, time_integration, i);
  }
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::stepSolver(MeshDevice<SimulationControl>& mesh,
                                                        const SourceTermDevice<SimulationControl>& source_term,
                                                        const TimeIntegration<SimulationControl>& time_integration) {
  this->copyBasisFunctionCoefficient();
  for (int i = 0; i < TimeIntegration<SimulationControl>::kStep; i++) {
    const Real stage_time = time_integration.getStageTime(i);
    this->rotateMesh(mesh, stage_time);
    if constexpr (SimulationControl::kBoundaryTime == BoundaryTimeEnum::TimeVarying) {
      this->updateBoundaryVariable(mesh, stage_time);
    }
    this->updateInterfaceVariable(mesh);
    this->computeVolumeGradientQuadrature(mesh);
    this->computeAdjacencyGradientQuadrature(mesh);
    this->updateGradientBasisFunctionCoefficient(mesh);
    if constexpr (IsNS<SimulationControl::kEquationModel>) {
      this->updateInterfaceVariableGradient(mesh);
    }
    this->computeVolumeQuadrature(mesh, source_term);
    this->computeAdjacencyQuadrature(mesh);
    this->updateBasisFunctionCoefficient(mesh, time_integration, i);
  }
  queue.wait();
}

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_TIME_INTEGRATION_CPP_
