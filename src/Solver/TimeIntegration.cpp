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
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ios>
#include <sycl/sycl.hpp>

#include "Mesh/ReadControl.cpp"
#include "Solver/PhysicalModel.cpp"
#include "Solver/SolveControl.cpp"
#include "Solver/SourceTerm.cpp"
#include "Solver/VariableConvertor.cpp"
#include "Solver/ViscousFlux.cpp"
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
  // Pure inviscid DG + ForwardEuler is linearly unstable for p >= 1; entries are conservative fallback scales.
  static constexpr std::array<Real, 5> kAdvectiveCFLScale{1.0_r / 6.0_r, 0.083476_r, 0.051773_r, 0.035693_r,
                                                          0.026306_r};
  static constexpr Real kViscousRealStabilityRadius = 2.0_r;
};

template <typename SimulationControl>
struct TimeIntegrationData<SimulationControl, TimeIntegrationEnum::HeunRK2> : TimeIntegrationBase {
  static constexpr int kStep = 2;
  static constexpr std::array<std::array<Real, 3>, kStep> kStepCoefficients{
      {{1.0_r, 0.0_r, 1.0_r}, {0.5_r, 0.5_r, 0.5_r}}};
  static constexpr std::array<Real, kStep> kButcherCoefficients{0.0_r, 1.0_r};
  // P1 matches the exact 1D upwind DG limit 1/3; p >= 2 are conservative fallbacks (inviscid RK2 is unstable for p>=2).
  static constexpr std::array<Real, 5> kAdvectiveCFLScale{1.0_r / 3.0_r, 0.166952_r, 0.103547_r, 0.071386_r,
                                                          0.052612_r};
  static constexpr Real kViscousRealStabilityRadius = 2.0_r;
};

template <typename SimulationControl>
struct TimeIntegrationData<SimulationControl, TimeIntegrationEnum::SSPRK3> : TimeIntegrationBase {
  static constexpr int kStep = 3;
  static constexpr std::array<std::array<Real, 3>, kStep> kStepCoefficients{
      {{1.0_r, 0.0_r, 1.0_r},
       {3.0_r / 4.0_r, 1.0_r / 4.0_r, 1.0_r / 4.0_r},
       {1.0_r / 3.0_r, 2.0_r / 3.0_r, 2.0_r / 3.0_r}}};
  static constexpr std::array<Real, kStep> kButcherCoefficients{0.0_r, 1.0_r, 0.5_r};
  // Exact 1D upwind Legendre DG stability limits for P1..P5 under SSPRK3.
  static constexpr std::array<Real, 5> kAdvectiveCFLScale{0.409590_r, 0.209754_r, 0.130094_r, 0.089687_r, 0.066100_r};
  static constexpr Real kViscousRealStabilityRadius = 2.512745_r;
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

template <typename SimulationControl>
[[nodiscard]] constexpr Real getViscousSpectralRadius(const Real viscous_stabilization_factor) {
  constexpr Usize kOrderIndex = static_cast<Usize>(SimulationControl::kPolynomialOrder - 1);
  if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
    // Exact 1D Legendre BR1 diffusion spectral radii for P1..P5 (h = 1, nu = 1).
    constexpr std::array<Real, 5> kBR1SpectralRadius{16.0000_r, 65.3067_r, 176.2805_r, 387.1915_r, 746.7009_r};
    return kBR1SpectralRadius[kOrderIndex];
  } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
    // 1D Legendre BR2 diffusion spectral radius: exact at eta = 1 and a tight (+0.3% max) upper bound for eta >= 2.
    constexpr std::array<Real, 5> kBR2UnitSpectralRadius{13.3485_r, 60.0000_r, 170.1249_r, 380.2351_r, 738.9049_r};
    constexpr std::array<Real, 5> kBR2SpectralRadiusSlope{24.0_r, 108.0_r, 320.0_r, 750.0_r, 1512.0_r};
    constexpr std::array<Real, 5> kBR2SpectralRadiusIntercept{12.0000_r, 69.8531_r, 220.0000_r, 524.0533_r,
                                                              1059.5918_r};
    return std::max(
        kBR2UnitSpectralRadius[kOrderIndex],
        kBR2SpectralRadiusSlope[kOrderIndex] * viscous_stabilization_factor - kBR2SpectralRadiusIntercept[kOrderIndex]);
  } else {
    return 0.0_r;
  }
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::computeVolumeElementDeltaTime(
    const Mesh<SimulationControl>& mesh, const Real courant_friedrichs_lewy_number, Real& delta_time) {
  const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
      mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
  using TimeIntegrationScheme = TimeIntegrationData<SimulationControl, SimulationControl::kTimeIntegration>;
  constexpr Usize kOrderIndex = static_cast<Usize>(SimulationControl::kPolynomialOrder - 1);
  constexpr Real kInverseAdvectiveCFLScale = 1.0_r / TimeIntegrationScheme::kAdvectiveCFLScale[kOrderIndex];
  [[maybe_unused]] constexpr Real kInverseViscousRealStabilityRadius =
      1.0_r / TimeIntegrationScheme::kViscousRealStabilityRadius;
  [[maybe_unused]] constexpr Real kBaseViscousStabilizationFactor =
      SimulationControl::kViscousFlux == ViscousFluxEnum::BR2
          ? kBR2StabilizationMultiplier * static_cast<Real>(VolumeElementTrait::kAdjacencyNumber)
          : 1.0_r;
  [[maybe_unused]] constexpr Real kBaseViscousOrderFactor =
      getViscousSpectralRadius<SimulationControl>(kBaseViscousStabilizationFactor) * kInverseViscousRealStabilityRadius;
  constexpr bool kUsePerElementBR2StabilizationFactor =
      IsNS<SimulationControl::kEquationModel> && SimulationControl::kViscousFlux == ViscousFluxEnum::BR2 &&
      VolumeElementTrait::kAdjacencyNumber < getMaxVolumeElementAdjacencyNumber<SimulationControl>();
  const Real local_delta_time = tbb::parallel_reduce(
      tbb::blocked_range<Isize>(0, this->number_), kRealMax,
      [&](const tbb::blocked_range<Isize>& range, Real min_delta_time) -> Real {
        for (Isize i = range.begin(); i != range.end(); i++) {
          Real max_advective_frequency = 0.0_r;
          [[maybe_unused]] Real max_viscous_frequency = 0.0_r;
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
            const Eigen::Vector<Real, SimulationControl::kDimension> relative_velocity =
                Variable<SimulationControl>::template getVector<ComputationalVariableEnum::Velocity>(
                    quadrature_node_computational_variable) -
                quadrature_node_rotation_velocity;
            const Real inverse_det_weight = 1.0_r / volume_element_mesh.jacobian_determinant_multiply_weight_(i)(j);
            Real advective_frequency = 0.0_r;
            [[maybe_unused]] Real metric_squared_norm_sum = 0.0_r;
            for (Isize m = 0; m < SimulationControl::kDimension; m++) {
              // Stored metric column is det(J)_q * w_q * grad_x(xi_m); normalize by det(J)_q * w_q * l_ref,m.
              const Eigen::Vector<Real, SimulationControl::kDimension> metric_vector =
                  (inverse_det_weight / VolumeElementTrait::kReferenceAxisLength[static_cast<Usize>(m)]) *
                  volume_element_mesh.jacobian_transpose_inverse_multiply_determinate_and_weight_(i).col(
                      j * SimulationControl::kDimension + m);
              const Real metric_squared_norm = metric_vector.squaredNorm();
              advective_frequency +=
                  std::abs(relative_velocity.dot(metric_vector)) + sound_speed * std::sqrt(metric_squared_norm);
              if constexpr (IsNS<SimulationControl::kEquationModel>) {
                metric_squared_norm_sum += metric_squared_norm;
              }
            }
            max_advective_frequency = std::max(max_advective_frequency, advective_frequency);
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
              const Real diffusivity = std::max(momentum_diffusivity, thermal_diffusivity);
              max_viscous_frequency = std::max(max_viscous_frequency, diffusivity * metric_squared_norm_sum);
            }
          }
          // Calibrated 1D RK-DG advective and BR1/BR2 viscous spectral radii with L1 coupling (upwind and BR2 share
          // negative-real checkerboard modes).
          Real inverse_delta_time = kInverseAdvectiveCFLScale * max_advective_frequency;
          if constexpr (IsNS<SimulationControl::kEquationModel>) {
            Real viscous_order_factor = kBaseViscousOrderFactor;
            if constexpr (kUsePerElementBR2StabilizationFactor) {
              const Real element_stabilization_factor =
                  kBR2StabilizationMultiplier *
                  static_cast<Real>(volume_element_mesh.br2_face_multiplier_(i).maxCoeff());
              viscous_order_factor = getViscousSpectralRadius<SimulationControl>(element_stabilization_factor) *
                                     kInverseViscousRealStabilityRadius;
            }
            inverse_delta_time += viscous_order_factor * max_viscous_frequency;
          }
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
    volume_element_solver.computeVolumeElementDeltaTime(mesh, this->courant_friedrichs_lewy_number_, this->delta_time_);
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

template <typename ScalarType, int ElementBlock, int MaxScalarsPerElement>
struct SharedFaceStaging {
  static_assert(MaxScalarsPerElement > 0, "SharedFaceStaging MaxScalarsPerElement must be positive.");
  // Odd element stride keeps both warp-contiguous stores along q_local and multi-element broadcasts bank-conflict-free.
  static constexpr int kElementStride{(MaxScalarsPerElement % 2 == 0) ? (MaxScalarsPerElement + 1)
                                                                      : MaxScalarsPerElement};
  static constexpr Usize kBufferSize{static_cast<Usize>(ElementBlock * kElementStride)};
  static constexpr Usize kBufferBytes{kBufferSize * sizeof(ScalarType)};

  const sycl::local_accessor<ScalarType, 1>& buffer_;

  [[nodiscard]] Usize elementOffset(const Isize local_element) const {
    return static_cast<Usize>(local_element * kElementStride);
  }

  template <typename VolumeElementTrait, int ComponentCount, int ThreadPerElement>
  void load(const Device::ElementWorkItem<ElementBlock, ThreadPerElement>& work_item, const Isize element_number,
            const Device::FaceContiguousArrayView<const ScalarType, VolumeElementTrait, ComponentCount> face_array,
            const Isize face_index, const Isize quadrature_number, const Isize destination_offset) const {
    static_assert(ThreadPerElement >= 32 && (ThreadPerElement % 32) == 0,
                  "SharedFaceStaging::load assumes warp-aligned ThreadPerElement.");
    const Isize local_id = static_cast<Isize>(work_item.item_.get_local_id(0));
    const Isize load_local_element = local_id / ThreadPerElement;
    const Isize load_lane = local_id % ThreadPerElement;
    const Isize load_element_index =
        static_cast<Isize>(work_item.item_.get_group_linear_id()) * ElementBlock + load_local_element;
    if (load_element_index < element_number) {
      const ScalarType* face_data = face_array.faceData(load_element_index, face_index);
      const Usize destination_base = this->elementOffset(load_local_element) + static_cast<Usize>(destination_offset);
      const Isize scalar_count = ComponentCount * quadrature_number;
      for (Isize offset = load_lane; offset < scalar_count; offset += ThreadPerElement) {
        this->buffer_[destination_base + static_cast<Usize>(offset)] = face_data[offset];
      }
    }
  }
};

template <typename VolumeElementTrait, bool IsSubtract, bool StageFace, int ComponentCount, int BatchSize,
          int ElementBlock, int ThreadPerElement, int StageScalars>
inline void addAdjacencyQuadratureProjectionToShared(
    const Device::ElementWorkItem<ElementBlock, ThreadPerElement>& work_item,
    [[maybe_unused]] const Isize element_number,
    const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
        nodal_adjacency_basis_function,
    const Device::FaceContiguousArrayView<const Real, VolumeElementTrait, ComponentCount> adjacency_quadrature_array,
    const Isize component_base, [[maybe_unused]] const SharedFaceStaging<Real, ElementBlock, StageScalars>& shared_face,
    Device::SharedMatrix<Real, BatchSize, VolumeElementTrait::kBasisFunctionNumber, ElementBlock>& shared_residual) {
  static_assert(!StageFace || StageScalars >= ComponentCount * VolumeElementTrait::kMaxAdjacencyQuadratureNumber,
                "SharedFaceStaging buffer is too small for adjacency quadrature staging.");
#pragma clang loop unroll(disable)
  for (Usize face = 0; face < VolumeElementTrait::kAdjacencyNumber; face++) {
    const Isize face_index = static_cast<Isize>(face);
    const Isize quadrature_number = VolumeElementTrait::kPerAdjacencyQuadratureNumber[face];
    const Isize basis_start = VolumeElementTrait::kAdjacencyBasisValueSequence[face];
    const Isize node_start = VolumeElementTrait::kAdjacencyNodeSequence[face];
    const Isize node_number = VolumeElementTrait::kPerAdjacencyNodeNumber[face];
    if constexpr (StageFace) {
      shared_face.load(work_item, element_number, adjacency_quadrature_array, face_index, quadrature_number, 0);
      work_item.barrier();
    }
    if (work_item.isValid()) {
      [[maybe_unused]] const Device::FaceMatrixView<const Real, ComponentCount> face_quadrature =
          adjacency_quadrature_array.face(work_item.element_index_, face_index);
      [[maybe_unused]] const Usize element_base = shared_face.elementOffset(work_item.local_element_);
      const Isize total_entries = BatchSize * node_number;
      for (Isize entry = work_item.local_thread_; entry < total_entries; entry += ThreadPerElement) {
        const Isize local_component = entry / node_number;
        const Isize face_node = entry % node_number;
        const Isize basis_index =
            VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_start + face_node)];
        const Isize value_start = basis_start + face_node * quadrature_number;
        [[maybe_unused]] const Usize row_base =
            element_base + static_cast<Usize>((component_base + local_component) * quadrature_number);
        Real face_sum = 0.0_r;
#pragma clang loop unroll_count(4)
        for (Isize quadrature_index = 0; quadrature_index < quadrature_number; quadrature_index++) {
          Real quadrature_value = 0.0_r;
          if constexpr (StageFace) {
            quadrature_value = shared_face.buffer_[row_base + static_cast<Usize>(quadrature_index)];
          } else {
            quadrature_value = face_quadrature(component_base + local_component, quadrature_index);
          }
          face_sum += quadrature_value * nodal_adjacency_basis_function(value_start + quadrature_index);
        }
        if constexpr (IsSubtract) {
          shared_residual(local_component, basis_index) -= face_sum;
        } else {
          shared_residual(local_component, basis_index) += face_sum;
        }
      }
    }
    work_item.barrier();
  }
}

template <typename VolumeElementTrait, typename SimulationControl, bool AccumulateToVolume, bool StageFace,
          int BatchSize, int SharedCols, int ElementBlock, int ThreadPerElement, int StageScalars>
inline void projectRank1FaceGradientToShared(
    const Device::ElementWorkItem<ElementBlock, ThreadPerElement>& work_item,
    [[maybe_unused]] const Isize element_number,
    const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
        nodal_adjacency_basis_function,
    const Device::FaceContiguousArrayView<const Real, VolumeElementTrait, SimulationControl::kConservedVariableNumber>
        gradient_adjacency_quadrature_array,
    const Device::FaceContiguousArrayView<const Real, VolumeElementTrait, VolumeElementTrait::kDimension>
        adjacency_normal_array,
    const Usize face, [[maybe_unused]] const Isize component_base,
    [[maybe_unused]] const SharedFaceStaging<Real, ElementBlock, StageScalars>& shared_face,
    Device::SharedMatrix<Real, BatchSize, SharedCols, ElementBlock>& shared_target) {
  constexpr int kMaxFaceQuadrature = VolumeElementTrait::kMaxAdjacencyQuadratureNumber;
  constexpr Isize kScalarCapacity =
      static_cast<Isize>(SimulationControl::kConservedVariableNumber) * static_cast<Isize>(kMaxFaceQuadrature);
  static_assert(
      !StageFace || StageScalars >= (SimulationControl::kConservedVariableNumber + VolumeElementTrait::kDimension) *
                                        kMaxFaceQuadrature,
      "SharedFaceStaging buffer is too small for rank-1 face gradient staging.");
  const Isize face_index = static_cast<Isize>(face);
  const Isize quadrature_number = VolumeElementTrait::kPerAdjacencyQuadratureNumber[face];
  const Isize basis_start = VolumeElementTrait::kAdjacencyBasisValueSequence[face];
  [[maybe_unused]] const Isize node_start = VolumeElementTrait::kAdjacencyNodeSequence[face];
  const Isize node_number = VolumeElementTrait::kPerAdjacencyNodeNumber[face];
  if constexpr (StageFace) {
    shared_face.load(work_item, element_number, gradient_adjacency_quadrature_array, face_index, quadrature_number, 0);
    shared_face.load(work_item, element_number, adjacency_normal_array, face_index, quadrature_number, kScalarCapacity);
    work_item.barrier();
  }
  if (work_item.isValid()) {
    [[maybe_unused]] const Device::FaceMatrixView<const Real, SimulationControl::kConservedVariableNumber> scalar_face =
        gradient_adjacency_quadrature_array.face(work_item.element_index_, face_index);
    [[maybe_unused]] const Device::FaceMatrixView<const Real, VolumeElementTrait::kDimension> normal_face =
        adjacency_normal_array.face(work_item.element_index_, face_index);
    [[maybe_unused]] const Usize element_base = shared_face.elementOffset(work_item.local_element_);
    if constexpr (BatchSize == SimulationControl::kConservedVariableNumber * SimulationControl::kDimension) {
      // Factor n(direction, q) * phi(face_node, q) once across all conserved variables.
      const Isize total_entries = SimulationControl::kDimension * node_number;
      for (Isize entry = work_item.local_thread_; entry < total_entries; entry += ThreadPerElement) {
        const Isize direction = entry / node_number;
        const Isize face_node = entry % node_number;
        const Isize target_col = [&]() -> Isize {
          if constexpr (AccumulateToVolume) {
            return VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_start + face_node)];
          } else {
            return face_node;
          }
        }();
        const Isize value_start = basis_start + face_node * quadrature_number;
        [[maybe_unused]] const Usize normal_row_base =
            element_base + static_cast<Usize>(kScalarCapacity + direction * quadrature_number);
        Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> face_sums;
        face_sums.setZero();
#pragma clang loop unroll_count(4)
        for (Isize quadrature_index = 0; quadrature_index < quadrature_number; quadrature_index++) {
          Real normal_value = 0.0_r;
          if constexpr (StageFace) {
            normal_value = shared_face.buffer_[normal_row_base + static_cast<Usize>(quadrature_index)];
          } else {
            normal_value = normal_face(direction, quadrature_index);
          }
          const Real normal_basis = normal_value * nodal_adjacency_basis_function(value_start + quadrature_index);
#pragma unroll
          for (Isize conserved = 0; conserved < SimulationControl::kConservedVariableNumber; conserved++) {
            Real scalar_value = 0.0_r;
            if constexpr (StageFace) {
              scalar_value =
                  shared_face
                      .buffer_[element_base + static_cast<Usize>(conserved * quadrature_number + quadrature_index)];
            } else {
              scalar_value = scalar_face(conserved, quadrature_index);
            }
            face_sums(conserved) += scalar_value * normal_basis;
          }
        }
#pragma unroll
        for (Isize conserved = 0; conserved < SimulationControl::kConservedVariableNumber; conserved++) {
          const Isize component = conserved * SimulationControl::kDimension + direction;
          if constexpr (AccumulateToVolume) {
            shared_target(component, target_col) += face_sums(conserved);
          } else {
            shared_target(component, target_col) = face_sums(conserved);
          }
        }
      }
    } else {
      const Isize total_entries = BatchSize * node_number;
      for (Isize entry = work_item.local_thread_; entry < total_entries; entry += ThreadPerElement) {
        const Isize local_component = entry / node_number;
        const Isize face_node = entry % node_number;
        const Isize target_col = [&]() -> Isize {
          if constexpr (AccumulateToVolume) {
            return VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_start + face_node)];
          } else {
            return face_node;
          }
        }();
        const Isize component = component_base + local_component;
        const Isize conserved = component / SimulationControl::kDimension;
        const Isize direction = component % SimulationControl::kDimension;
        const Isize value_start = basis_start + face_node * quadrature_number;
        [[maybe_unused]] const Usize scalar_row_base = element_base + static_cast<Usize>(conserved * quadrature_number);
        [[maybe_unused]] const Usize normal_row_base =
            element_base + static_cast<Usize>(kScalarCapacity + direction * quadrature_number);
        Real face_sum = 0.0_r;
#pragma clang loop unroll_count(4)
        for (Isize quadrature_index = 0; quadrature_index < quadrature_number; quadrature_index++) {
          Real normal_value = 0.0_r;
          Real scalar_value = 0.0_r;
          if constexpr (StageFace) {
            normal_value = shared_face.buffer_[normal_row_base + static_cast<Usize>(quadrature_index)];
            scalar_value = shared_face.buffer_[scalar_row_base + static_cast<Usize>(quadrature_index)];
          } else {
            normal_value = normal_face(direction, quadrature_index);
            scalar_value = scalar_face(conserved, quadrature_index);
          }
          face_sum += (normal_value * scalar_value) * nodal_adjacency_basis_function(value_start + quadrature_index);
        }
        if constexpr (AccumulateToVolume) {
          shared_target(local_component, target_col) += face_sum;
        } else {
          shared_target(local_component, target_col) = face_sum;
        }
      }
    }
  }
  work_item.barrier();
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void
VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementBasisFunctionCoefficient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
    const TimeIntegration<SimulationControl>& time_integration, const int rk_step) {
  using WorkGroup =
      Device::VolumeWorkGroup<VolumeElementTrait::kBasisFunctionNumber, SimulationControl::kConservedVariableNumber>;
  using SharedResidual = Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber,
                                              VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  constexpr int kMaxFaceQuadrature = VolumeElementTrait::kMaxAdjacencyQuadratureNumber;
  using SharedFace = SharedFaceStaging<Real, WorkGroup::kElementBlock,
                                       SimulationControl::kConservedVariableNumber * kMaxFaceQuadrature>;
  constexpr bool kStageFace =
      Device::canStageFaceInShared<SharedResidual::kBufferBytes, SharedFace::kBufferBytes, kMaxFaceQuadrature>();
  static_assert(
      SharedResidual::kBufferBytes +
              (kStageFace ? SharedFace::kBufferBytes + Device::kSharedMemoryAlignmentHeadroomBytes : Usize{0}) <=
          kDeviceMaxSharedMemoryBytes,
      "Basis function update shared memory exceeds kDeviceMaxSharedMemoryBytes.");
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
  const Device::FaceContiguousArrayView<const Real, VolumeElementTrait, SimulationControl::kConservedVariableNumber>
      variable_adjacency_quadrature_array = this->variable_adjacency_quadrature_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_array = this->variable_basis_function_coefficient_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_last_array = this->variable_basis_function_coefficient_last_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_residual_buffer{sycl::range<1>{SharedResidual::kBufferSize}, cgh};
    sycl::local_accessor<Real, 1> shared_face_buffer{sycl::range<1>{kStageFace ? SharedFace::kBufferSize : Usize{1}},
                                                     cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedResidual shared_residual{shared_residual_buffer, work_item.local_element_};
      const SharedFace shared_face{shared_face_buffer};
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
      addAdjacencyQuadratureProjectionToShared<VolumeElementTrait, true, kStageFace>(
          work_item, element_number, nodal_adjacency_basis_function, variable_adjacency_quadrature_array, 0,
          shared_face, shared_residual);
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
template <Usize FaceIndex>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::computeAdjacencyGradientFaceProjection(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh, const Isize element_index,
    Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                  VolumeElementTrait::kPerAdjacencyNodeNumber[FaceIndex]>& projection) const {
  constexpr int kFaceQuadratureNumber = VolumeElementTrait::kPerAdjacencyQuadratureNumber[FaceIndex];
  constexpr int kFaceNodeNumber = VolumeElementTrait::kPerAdjacencyNodeNumber[FaceIndex];
  constexpr int kQuadratureStart = VolumeElementTrait::kAdjacencyQuadratureSequence[FaceIndex];
  const Eigen::Map<const Eigen::Matrix<Real, kFaceQuadratureNumber, kFaceNodeNumber>> nodal_adjacency_basis_function(
      volume_element_mesh.nodal_adjacency_basis_function_.data() +
      VolumeElementTrait::kAdjacencyBasisValueSequence[FaceIndex]);
  const Eigen::Ref<const Eigen::Matrix<Real, SimulationControl::kDimension, kFaceQuadratureNumber>> face_normal =
      volume_element_mesh.adjacency_normal_vector_(element_index)
          .template middleCols<kFaceQuadratureNumber>(kQuadratureStart);
  const Eigen::Ref<const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, kFaceQuadratureNumber>>
      face_gradient_jump = this->variable_gradient_adjacency_quadrature_(element_index)
                               .template middleCols<kFaceQuadratureNumber>(kQuadratureStart);
  Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                kFaceQuadratureNumber>
      face_gradient_flux;
  for (Isize conserved = 0; conserved < SimulationControl::kConservedVariableNumber; conserved++) {
    for (Isize direction = 0; direction < SimulationControl::kDimension; direction++) {
      face_gradient_flux.row(conserved * SimulationControl::kDimension + direction) =
          face_normal.row(direction).cwiseProduct(face_gradient_jump.row(conserved));
    }
  }
  projection.noalias() = face_gradient_flux * nodal_adjacency_basis_function;
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void
VolumeElementSolver<VolumeElementTrait, SimulationControl>::updateVolumeElementGradientBasisFunctionCoefficient(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh) {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      const Eigen::Matrix<Real, VolumeElementTrait::kBasisFunctionNumber, VolumeElementTrait::kBasisFunctionNumber>&
          mass_inverse = volume_element_mesh.local_mass_matrix_inverse_(i);
      // Strong-form base gradient projects +int_{Omega_E} (grad u_h) phi_i dV directly against M_E^{-1}.
      if constexpr (IsEuler<SimulationControl::kEquationModel>) {
        this->variable_volume_gradient_basis_function_coefficient_(i).noalias() =
            this->variable_volume_gradient_residual_(i) * mass_inverse;
      } else if constexpr (IsNS<SimulationControl::kEquationModel>) {
        if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                        VolumeElementTrait::kBasisFunctionNumber>
              variable_gradient_residual = this->variable_volume_gradient_residual_(i);
          static_for<VolumeElementTrait::kAdjacencyNumber>([&]<Usize I> {
            Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kPerAdjacencyNodeNumber[I]>
                projection;
            this->template computeAdjacencyGradientFaceProjection<I>(volume_element_mesh, i, projection);
            for (Isize a = 0; a < VolumeElementTrait::kPerAdjacencyNodeNumber[I]; a++) {
              const Isize n = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(
                  VolumeElementTrait::kAdjacencyNodeSequence[I] + a)];
              variable_gradient_residual.col(n) += projection.col(a);
            }
          });
          this->variable_gradient_basis_function_coefficient_(i).noalias() = variable_gradient_residual * mass_inverse;
        } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
          constexpr bool kUsePerElementBR2FaceMultiplier =
              VolumeElementTrait::kAdjacencyNumber < getMaxVolumeElementAdjacencyNumber<SimulationControl>();
          const Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                              VolumeElementTrait::kBasisFunctionNumber>
              base_gradient = this->variable_volume_gradient_residual_(i) * mass_inverse;
          this->variable_gradient_basis_function_coefficient_(i) = base_gradient;
          static_for<VolumeElementTrait::kAdjacencyNumber>([&]<Usize I> {
            Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kPerAdjacencyNodeNumber[I]>
                projection;
            this->template computeAdjacencyGradientFaceProjection<I>(volume_element_mesh, i, projection);
            const Eigen::Map<const Eigen::Vector<Isize, VolumeElementTrait::kPerAdjacencyNodeNumber[I]>> node_index(
                VolumeElementTrait::kPerAdjacencyNodeIndex.data() + VolumeElementTrait::kAdjacencyNodeSequence[I]);
            Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
                face_lifting;
            face_lifting.noalias() = projection * mass_inverse(node_index, Eigen::placeholders::all);
            Real stabilization_factor =
                kBR2StabilizationMultiplier * static_cast<Real>(VolumeElementTrait::kAdjacencyNumber);
            if constexpr (kUsePerElementBR2FaceMultiplier) {
              stabilization_factor =
                  kBR2StabilizationMultiplier *
                  static_cast<Real>(volume_element_mesh.br2_face_multiplier_(i)(static_cast<Isize>(I)));
            }
            this->variable_interface_gradient_basis_function_coefficient_(i)(
                Eigen::placeholders::all, Eigen::seqN(Eigen::fix<VolumeElementTrait::kAdjacencyNodeSequence[I]>,
                                                      Eigen::fix<VolumeElementTrait::kPerAdjacencyNodeNumber[I]>)) =
                base_gradient(Eigen::placeholders::all, node_index) +
                stabilization_factor * face_lifting(Eigen::placeholders::all, node_index);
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
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementBR1Gradient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh) {
  constexpr Isize kGradientComponentNumber =
      SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
  using WorkGroup = Device::GradientWorkGroup<VolumeElementTrait::kBasisFunctionNumber, kGradientComponentNumber>;
  constexpr Isize kBatchSize =
      Device::getGradientBatchSize<SimulationControl::kConservedVariableNumber, SimulationControl::kDimension,
                                   VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>();
  using SharedResidual =
      Device::SharedMatrix<Real, kBatchSize, VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  constexpr int kMaxFaceQuadrature = VolumeElementTrait::kMaxAdjacencyQuadratureNumber;
  using SharedFace = SharedFaceStaging<Real, WorkGroup::kElementBlock,
                                       (SimulationControl::kConservedVariableNumber + VolumeElementTrait::kDimension) *
                                           kMaxFaceQuadrature>;
  constexpr bool kStageFace =
      Device::canStageFaceInShared<SharedResidual::kBufferBytes, SharedFace::kBufferBytes, kMaxFaceQuadrature>();
  static_assert(
      SharedResidual::kBufferBytes +
              (kStageFace ? SharedFace::kBufferBytes + Device::kSharedMemoryAlignmentHeadroomBytes : Usize{0}) <=
          kDeviceMaxSharedMemoryBytes,
      "Fused BR1 gradient shared memory exceeds kDeviceMaxSharedMemoryBytes.");
  const Isize element_number = this->number_;
  const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
      nodal_adjacency_basis_function = volume_element_mesh.nodal_adjacency_basis_function_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      local_mass_matrix_inverse_array = volume_element_mesh.local_mass_matrix_inverse_.view();
  const Device::ArrayView<const Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_residual_array = this->variable_volume_gradient_residual_.view();
  const Device::FaceContiguousArrayView<const Real, VolumeElementTrait, SimulationControl::kConservedVariableNumber>
      variable_gradient_adjacency_quadrature_array = this->variable_gradient_adjacency_quadrature_.view();
  const Device::FaceContiguousArrayView<const Real, VolumeElementTrait, VolumeElementTrait::kDimension>
      adjacency_normal_vector_array = volume_element_mesh.adjacency_normal_vector_.view();
  const Device::ArrayView<Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_gradient_basis_function_coefficient_array = this->variable_gradient_basis_function_coefficient_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_residual_buffer{sycl::range<1>{SharedResidual::kBufferSize}, cgh};
    sycl::local_accessor<Real, 1> shared_face_buffer{sycl::range<1>{kStageFace ? SharedFace::kBufferSize : Usize{1}},
                                                     cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedResidual shared_residual{shared_residual_buffer, work_item.local_element_};
      const SharedFace shared_face{shared_face_buffer};
      for (Isize component_base = 0; component_base < kGradientComponentNumber; component_base += kBatchSize) {
        if (work_item.isValid()) {
          const Device::MatrixView<const Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>
              volume_gradient_residual =
                  variable_volume_gradient_residual_array.view(work_item.element_index_, element_number);
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
#pragma unroll
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              shared_residual(local_component, basis_index) =
                  volume_gradient_residual(component_base + local_component, basis_index);
            }
          }
        }
        work_item.barrier();
#pragma clang loop unroll(disable)
        for (Usize face = 0; face < VolumeElementTrait::kAdjacencyNumber; face++) {
          projectRank1FaceGradientToShared<VolumeElementTrait, SimulationControl, true, kStageFace>(
              work_item, element_number, nodal_adjacency_basis_function, variable_gradient_adjacency_quadrature_array,
              adjacency_normal_vector_array, face, component_base, shared_face, shared_residual);
        }
        if (work_item.isValid()) {
          const Device::MatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                   VolumeElementTrait::kBasisFunctionNumber>
              local_mass_matrix_inverse =
                  local_mass_matrix_inverse_array.view(work_item.element_index_, element_number);
          const Device::MatrixView<Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>
              variable_gradient_basis_function_coefficient =
                  variable_gradient_basis_function_coefficient_array.view(work_item.element_index_, element_number);
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
            Device::StaticVector<Real, kBatchSize> mass_sums;
            multiplySharedResidualByMassInverse(shared_residual, local_mass_matrix_inverse, basis_index, mass_sums);
#pragma unroll
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              variable_gradient_basis_function_coefficient(component_base + local_component, basis_index) =
                  mass_sums(local_component);
            }
          }
        }
        if constexpr (kBatchSize < kGradientComponentNumber) {
          if (component_base + kBatchSize < kGradientComponentNumber) {
            work_item.barrier();
          }
        }
      }
    });
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementBR2Gradient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh) {
  constexpr Isize kGradientComponentNumber =
      SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
  constexpr Isize kSharedCols =
      2 * VolumeElementTrait::kBasisFunctionNumber + VolumeElementTrait::kMaxAdjacencyNodeNumber;
  using WorkGroup =
      Device::GradientWorkGroup<VolumeElementTrait::kBasisFunctionNumber, kGradientComponentNumber, kSharedCols>;
  constexpr Isize kBatchSize =
      Device::getGradientBatchSize<SimulationControl::kConservedVariableNumber, SimulationControl::kDimension,
                                   kSharedCols, WorkGroup::kElementBlock>();
  using SharedVolume =
      Device::SharedMatrix<Real, kBatchSize, VolumeElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  using SharedFaceProjection =
      Device::SharedMatrix<Real, kBatchSize, VolumeElementTrait::kMaxAdjacencyNodeNumber, WorkGroup::kElementBlock>;
  constexpr int kMaxFaceQuadrature = VolumeElementTrait::kMaxAdjacencyQuadratureNumber;
  using SharedFace = SharedFaceStaging<Real, WorkGroup::kElementBlock,
                                       (SimulationControl::kConservedVariableNumber + VolumeElementTrait::kDimension) *
                                           kMaxFaceQuadrature>;
  constexpr bool kStageFace =
      Device::canStageFaceInShared<2 * SharedVolume::kBufferBytes + SharedFaceProjection::kBufferBytes,
                                   SharedFace::kBufferBytes, kMaxFaceQuadrature>();
  static_assert(
      2 * SharedVolume::kBufferBytes + SharedFaceProjection::kBufferBytes +
              (kStageFace ? SharedFace::kBufferBytes + Device::kSharedMemoryAlignmentHeadroomBytes : Usize{0}) <=
          kDeviceMaxSharedMemoryBytes,
      "Fused BR2 gradient shared memory exceeds kDeviceMaxSharedMemoryBytes.");
  constexpr bool kUsePerElementBR2FaceMultiplier =
      VolumeElementTrait::kAdjacencyNumber < getMaxVolumeElementAdjacencyNumber<SimulationControl>();
  const Isize element_number = this->number_;
  const Device::DenseVectorView<const Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber>
      nodal_adjacency_basis_function = volume_element_mesh.nodal_adjacency_basis_function_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      local_mass_matrix_inverse_array = volume_element_mesh.local_mass_matrix_inverse_.view();
  const Device::ArrayView<const Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_residual_array = this->variable_volume_gradient_residual_.view();
  const Device::FaceContiguousArrayView<const Real, VolumeElementTrait, SimulationControl::kConservedVariableNumber>
      variable_gradient_adjacency_quadrature_array = this->variable_gradient_adjacency_quadrature_.view();
  const Device::FaceContiguousArrayView<const Real, VolumeElementTrait, VolumeElementTrait::kDimension>
      adjacency_normal_vector_array = volume_element_mesh.adjacency_normal_vector_.view();
  [[maybe_unused]] const Device::ArrayView<const std::uint8_t, VolumeElementTrait::kAdjacencyNumber>
      br2_face_multiplier_array = volume_element_mesh.br2_face_multiplier_.view();
  const Device::ArrayView<Real, kGradientComponentNumber, VolumeElementTrait::kAllAdjacencyNodeNumber>
      variable_interface_gradient_basis_function_coefficient_array =
          this->variable_interface_gradient_basis_function_coefficient_.view();
  const Device::ArrayView<Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_gradient_basis_function_coefficient_array = this->variable_gradient_basis_function_coefficient_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_base_buffer{sycl::range<1>{SharedVolume::kBufferSize}, cgh};
    sycl::local_accessor<Real, 1> shared_total_buffer{sycl::range<1>{SharedVolume::kBufferSize}, cgh};
    sycl::local_accessor<Real, 1> shared_face_buffer{sycl::range<1>{SharedFaceProjection::kBufferSize}, cgh};
    sycl::local_accessor<Real, 1> shared_face_stage_buffer{
        sycl::range<1>{kStageFace ? SharedFace::kBufferSize : Usize{1}}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedVolume shared_base{shared_base_buffer, work_item.local_element_};
      SharedVolume shared_total{shared_total_buffer, work_item.local_element_};
      SharedFaceProjection shared_face_projection{shared_face_buffer, work_item.local_element_};
      const SharedFace shared_face_stage{shared_face_stage_buffer};
      for (Isize component_base = 0; component_base < kGradientComponentNumber; component_base += kBatchSize) {
        if (work_item.isValid()) {
          const Device::MatrixView<const Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>
              volume_gradient_residual =
                  variable_volume_gradient_residual_array.view(work_item.element_index_, element_number);
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
#pragma unroll
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              shared_total(local_component, basis_index) =
                  volume_gradient_residual(component_base + local_component, basis_index);
            }
          }
        }
        work_item.barrier();
        if (work_item.isValid()) {
          const Device::MatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                   VolumeElementTrait::kBasisFunctionNumber>
              local_mass_matrix_inverse =
                  local_mass_matrix_inverse_array.view(work_item.element_index_, element_number);
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
            Device::StaticVector<Real, kBatchSize> base_sums;
            multiplySharedResidualByMassInverse(shared_total, local_mass_matrix_inverse, basis_index, base_sums);
#pragma unroll
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              shared_base(local_component, basis_index) = base_sums(local_component);
            }
          }
        }
        work_item.barrier();
#pragma clang loop unroll(disable)
        for (Usize face = 0; face < VolumeElementTrait::kAdjacencyNumber; face++) {
          const Isize node_start = VolumeElementTrait::kAdjacencyNodeSequence[face];
          const Isize node_number = VolumeElementTrait::kPerAdjacencyNodeNumber[face];
          projectRank1FaceGradientToShared<VolumeElementTrait, SimulationControl, false, kStageFace>(
              work_item, element_number, nodal_adjacency_basis_function, variable_gradient_adjacency_quadrature_array,
              adjacency_normal_vector_array, face, component_base, shared_face_stage, shared_face_projection);
          if (work_item.isValid()) {
            const Device::MatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                     VolumeElementTrait::kBasisFunctionNumber>
                local_mass_matrix_inverse =
                    local_mass_matrix_inverse_array.view(work_item.element_index_, element_number);
            const Device::MatrixView<Real, kGradientComponentNumber, VolumeElementTrait::kAllAdjacencyNodeNumber>
                variable_interface_gradient_basis_function_coefficient =
                    variable_interface_gradient_basis_function_coefficient_array.view(work_item.element_index_,
                                                                                      element_number);
            Real stabilization_factor =
                kBR2StabilizationMultiplier * static_cast<Real>(VolumeElementTrait::kAdjacencyNumber);
            if constexpr (kUsePerElementBR2FaceMultiplier) {
              stabilization_factor = kBR2StabilizationMultiplier *
                                     static_cast<Real>(br2_face_multiplier_array.view(
                                         work_item.element_index_, element_number)(static_cast<Isize>(face)));
            }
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
#pragma unroll
              for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
                if (face == 0) {
                  shared_total(local_component, basis_index) =
                      shared_base(local_component, basis_index) + lift_sums(local_component);
                } else {
                  shared_total(local_component, basis_index) += lift_sums(local_component);
                }
              }
              const Isize face_node = VolumeElementTrait::kVolumeToAdjacencyNodeIndex[static_cast<Usize>(
                  static_cast<Isize>(face) * VolumeElementTrait::kBasisFunctionNumber + basis_index)];
              if (face_node >= 0) {
                const Isize trace_column = node_start + face_node;
#pragma unroll
                for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
                  variable_interface_gradient_basis_function_coefficient(component_base + local_component,
                                                                         trace_column) =
                      shared_base(local_component, basis_index) + stabilization_factor * lift_sums(local_component);
                }
              }
            }
          }
          if (face + 1 < VolumeElementTrait::kAdjacencyNumber) {
            work_item.barrier();
          }
        }
        if (work_item.isValid()) {
          const Device::MatrixView<Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>
              variable_gradient_basis_function_coefficient =
                  variable_gradient_basis_function_coefficient_array.view(work_item.element_index_, element_number);
          for (Isize basis_index = work_item.local_thread_; basis_index < VolumeElementTrait::kBasisFunctionNumber;
               basis_index += WorkGroup::kThreadPerElement) {
#pragma unroll
            for (Isize local_component = 0; local_component < kBatchSize; local_component++) {
              variable_gradient_basis_function_coefficient(component_base + local_component, basis_index) =
                  shared_total(local_component, basis_index);
            }
          }
        }
        if constexpr (kBatchSize < kGradientComponentNumber) {
          if (component_base + kBatchSize < kGradientComponentNumber) {
            work_item.barrier();
          }
        }
      }
    });
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void
VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::updateVolumeElementGradientBasisFunctionCoefficient(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh) {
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
    if constexpr (IsNS<SimulationControl::kEquationModel>) {
      this->computeVolumeGradientQuadrature(mesh);
      this->computeAdjacencyGradientQuadrature(mesh);
      this->updateGradientBasisFunctionCoefficient(mesh);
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
    if constexpr (IsNS<SimulationControl::kEquationModel>) {
      this->computeVolumeGradientQuadrature(mesh);
      this->computeAdjacencyGradientQuadrature(mesh);
      this->updateGradientBasisFunctionCoefficient(mesh);
      this->updateInterfaceVariableGradient(mesh);
    }
    this->computeVolumeQuadrature(mesh, source_term);
    this->computeAdjacencyQuadrature(mesh);
    this->updateBasisFunctionCoefficient(mesh, time_integration, i);
  }
}

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_TIME_INTEGRATION_CPP_
