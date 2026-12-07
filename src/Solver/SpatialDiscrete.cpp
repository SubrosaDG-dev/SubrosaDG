/**
 * @file SpatialDiscrete.cpp
 * @brief The header file of SubrosaDG spatial discrete.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-11-16
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_SPATIAL_DISCRETE_CPP_
#define SUBROSA_DG_SPATIAL_DISCRETE_CPP_

#include <oneapi/tbb.h>

#include <Eigen/Core>
#include <array>
#include <sycl/sycl.hpp>

#include "Mesh/ReadControl.cpp"
#include "Solver/ConvectiveFlux.cpp"
#include "Solver/SimulationControl.cpp"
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

template <typename SimulationControl>
consteval Isize getAdjacencySharedRowNumber() {
  if constexpr (IsEuler<SimulationControl::kEquationModel>) {
    return SimulationControl::kConservedVariableNumber;
  } else if constexpr (IsNS<SimulationControl::kEquationModel>) {
    return SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
  }
}

template <typename AdjacencyElementTrait, typename SimulationControl>
[[nodiscard]] inline Isize getAdjacencyElementAccumulateQuadratureNumber(const AdjacencyParent& parent) {
  return dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
      parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> Isize {
        return VolumeElementTrait::kAdjacencyQuadratureSequence[static_cast<Usize>(parent.adjacency_sequence_)];
      });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::computeVolumeElementQuadrature(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
    [[maybe_unused]] const SourceTerm<SimulationControl>& source_term) {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber,
                    VolumeElementTrait::kQuadratureNumber * SimulationControl::kDimension>
          variable_quadrature;
      [[maybe_unused]] Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber,
                                     VolumeElementTrait::kQuadratureNumber> variable_source_quadrature;
      for (Isize j = 0; j < VolumeElementTrait::kQuadratureNumber; j++) {
        Eigen::Vector<Real, SimulationControl::kDimension> quadrature_node_rotation_velocity;
        Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> quadrature_node_conserved_variable;
        Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber> quadrature_node_computational_variable;
        if (i >= this->static_number_) {
          VolumeElementVariable<VolumeElementTrait, SimulationControl>::getRotationVelocity(
              volume_element_mesh, *this, quadrature_node_rotation_velocity, i, j);
        } else {
          quadrature_node_rotation_velocity.setZero();
        }
        VolumeElementVariable<VolumeElementTrait, SimulationControl>::get(volume_element_mesh, *this,
                                                                          quadrature_node_conserved_variable, i, j);
        Variable<SimulationControl>::convertComputationalFromConserved(quadrature_node_conserved_variable,
                                                                       quadrature_node_computational_variable);
        const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>&
            jacobian_transpose_inverse_multiply_determinate_and_weight =
                volume_element_mesh.jacobian_transpose_inverse_multiply_determinate_and_weight_(i)(
                    Eigen::placeholders::all,
                    Eigen::seqN(j * SimulationControl::kDimension, Eigen::fix<SimulationControl::kDimension>));
        Eigen::Ref<Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, SimulationControl::kDimension>>
            quadrature_node_variable_quadrature =
                variable_quadrature(Eigen::placeholders::all, Eigen::seqN(j * SimulationControl::kDimension,
                                                                          Eigen::fix<SimulationControl::kDimension>));
        quadrature_node_variable_quadrature.setZero();
        ConvectiveFlux<SimulationControl>::addVariableQuadratureRawFlux(
            quadrature_node_rotation_velocity, quadrature_node_conserved_variable,
            quadrature_node_computational_variable, jacobian_transpose_inverse_multiply_determinate_and_weight,
            quadrature_node_variable_quadrature);
        if constexpr (IsNS<SimulationControl::kEquationModel>) {
          Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
              quadrature_node_conserved_variable_gradient;
          Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
              quadrature_node_primitive_variable_gradient;
          VolumeElementVariableGradient<VolumeElementTrait, SimulationControl>::template get<
              SimulationControl::kViscousFlux>(volume_element_mesh, *this, quadrature_node_conserved_variable_gradient,
                                               i, j);
          VariableGradient<SimulationControl>::convertPrimitiveFromConserved(
              quadrature_node_computational_variable, quadrature_node_conserved_variable_gradient,
              quadrature_node_primitive_variable_gradient);
          ViscousFlux<SimulationControl>::minusVariableQuadratureRawFlux(
              quadrature_node_computational_variable, quadrature_node_primitive_variable_gradient,
              jacobian_transpose_inverse_multiply_determinate_and_weight, quadrature_node_variable_quadrature);
        }
        if constexpr (SimulationControl::kSourceTerm != SourceTermEnum::None) {
          Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>>
              quadrature_node_source_quadrature = variable_source_quadrature.col(j);
          source_term.computeSourceQuadrature(quadrature_node_computational_variable, quadrature_node_source_quadrature,
                                              volume_element_mesh.jacobian_determinant_multiply_weight_(i)(j));
        }
      }
      this->variable_residual_(i).noalias() = variable_quadrature * volume_element_mesh.nodal_gradient_basis_function_;
      if constexpr (SimulationControl::kSourceTerm != SourceTermEnum::None) {
        this->variable_residual_(i).noalias() += variable_source_quadrature * volume_element_mesh.nodal_basis_function_;
      }
    }
  });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::computeVolumeQuadrature(
    const Mesh<SimulationControl>& mesh, [[maybe_unused]] const SourceTerm<SimulationControl>& source_term) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
        mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.computeVolumeElementQuadrature(volume_element_mesh, source_term);
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::computeVolumeElementQuadrature(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
    [[maybe_unused]] const SourceTermDevice<SimulationControl>& source_term) {
  if (this->number_ == 0) {
    return;
  }
  using WorkGroup = Device::VolumeWorkGroup<VolumeElementTrait::kBasisFunctionNumber>;
  constexpr Isize kQuadratureTile = WorkGroup::kThreadPerElement;
  constexpr Isize kColumnsPerThread = WorkGroup::getColumnsPerThread(VolumeElementTrait::kBasisFunctionNumber);
  constexpr Isize kSharedFluxRows = SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
  constexpr Isize kSharedTotalRows = (SimulationControl::kSourceTerm != SourceTermEnum::None)
                                         ? (kSharedFluxRows + SimulationControl::kConservedVariableNumber)
                                         : kSharedFluxRows;
  using SharedFlux = Device::SharedMatrix<Real, kSharedTotalRows, kQuadratureTile, WorkGroup::kElementBlock>;
  const Isize element_number = this->number_;
  const Isize static_number = this->static_number_;
  const Device::DenseMatrixView<const Real, VolumeElementTrait::kQuadratureNumber,
                                VolumeElementTrait::kBasisFunctionNumber>
      nodal_basis_function = volume_element_mesh.nodal_basis_function_.view();
  const Device::DenseMatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                VolumeElementTrait::kDimension * VolumeElementTrait::kQuadratureNumber>
      nodal_gradient_basis_function_transpose = volume_element_mesh.nodal_gradient_basis_function_transpose_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kDimension,
                          VolumeElementTrait::kDimension * VolumeElementTrait::kQuadratureNumber>
      jacobian_transpose_inverse_array =
          volume_element_mesh.jacobian_transpose_inverse_multiply_determinate_and_weight_.view();
  [[maybe_unused]] const Device::ArrayView<const Real, VolumeElementTrait::kQuadratureNumber>
      jacobian_determinant_multiply_weight_array = volume_element_mesh.jacobian_determinant_multiply_weight_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_array = this->variable_basis_function_coefficient_.view();
  const Device::ArrayView<const Real, SimulationControl::kDimension, VolumeElementTrait::kAllNodeNumber>
      variable_rotation_velocity_coefficient_array = this->variable_rotation_velocity_coefficient_.view();
  [[maybe_unused]] Device::ArrayView<
      const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
      VolumeElementTrait::kBasisFunctionNumber> variable_gradient_basis_function_coefficient_array;
  if constexpr (IsNS<SimulationControl::kEquationModel>) {
    variable_gradient_basis_function_coefficient_array = this->variable_gradient_basis_function_coefficient_.view();
  }
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber, VolumeElementTrait::kBasisFunctionNumber>
      variable_residual_array = this->variable_residual_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_flux_buffer{sycl::range<1>{SharedFlux::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedFlux shared_flux{shared_flux_buffer, work_item.local_element_};
      Device::StaticMatrix<Real, SimulationControl::kConservedVariableNumber, kColumnsPerThread> residual_accumulator;
      residual_accumulator.setZero();
      for (Isize quadrature_base = 0; quadrature_base < VolumeElementTrait::kQuadratureNumber;
           quadrature_base += kQuadratureTile) {
        const Isize quadrature_index = quadrature_base + work_item.local_thread_;
        if (work_item.isValid() && quadrature_index < VolumeElementTrait::kQuadratureNumber) {
          Device::StaticVector<Real, SimulationControl::kDimension> quadrature_node_rotation_velocity;
          Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> quadrature_node_conserved_variable;
          Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
              quadrature_node_computational_variable;
          if (work_item.element_index_ >= static_number) {
            VolumeElementVariableDevice<VolumeElementTrait, SimulationControl>::getRotationVelocity(
                nodal_basis_function, variable_rotation_velocity_coefficient_array, element_number,
                quadrature_node_rotation_velocity, work_item.element_index_, quadrature_index);
          } else {
            quadrature_node_rotation_velocity.setZero();
          }
          VolumeElementVariableDevice<VolumeElementTrait, SimulationControl>::get(
              nodal_basis_function, variable_basis_function_coefficient_array, element_number,
              quadrature_node_conserved_variable, work_item.element_index_, quadrature_index);
          VariableDevice<SimulationControl>::convertComputationalFromConserved(quadrature_node_conserved_variable,
                                                                               quadrature_node_computational_variable);
          const Device::MatrixView<const Real, SimulationControl::kDimension, SimulationControl::kDimension>
              jacobian_transpose_inverse_multiply_determinate_and_weight = jacobian_transpose_inverse_array.slice(
                  work_item.element_index_, element_number, Device::Slice<SimulationControl::kDimension>::all(),
                  Device::Slice<SimulationControl::kDimension>::seqN(quadrature_index * SimulationControl::kDimension));
          Device::StaticMatrix<Real, SimulationControl::kConservedVariableNumber, SimulationControl::kDimension>
              local_flux;
          local_flux.setZero();
          const Device::DenseMatrixView<Real, SimulationControl::kConservedVariableNumber,
                                        SimulationControl::kDimension>
              local_flux_view = local_flux.view();
          ConvectiveFluxDevice<SimulationControl>::addVariableQuadratureRawFlux(
              quadrature_node_rotation_velocity, quadrature_node_conserved_variable,
              quadrature_node_computational_variable, jacobian_transpose_inverse_multiply_determinate_and_weight,
              local_flux_view);
          if constexpr (IsNS<SimulationControl::kEquationModel>) {
            Device::StaticVector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
                quadrature_node_conserved_variable_gradient;
            Device::StaticVector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
                quadrature_node_primitive_variable_gradient;
            VolumeElementVariableGradientDevice<VolumeElementTrait, SimulationControl>::get(
                nodal_basis_function, variable_gradient_basis_function_coefficient_array, element_number,
                quadrature_node_conserved_variable_gradient, work_item.element_index_, quadrature_index);
            VariableGradientDevice<SimulationControl>::convertPrimitiveFromConserved(
                quadrature_node_computational_variable, quadrature_node_conserved_variable_gradient,
                quadrature_node_primitive_variable_gradient);
            ViscousFluxDevice<SimulationControl>::minusVariableQuadratureRawFlux(
                quadrature_node_computational_variable, quadrature_node_primitive_variable_gradient,
                jacobian_transpose_inverse_multiply_determinate_and_weight, local_flux_view);
          }
#pragma unroll
          for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
#pragma unroll
            for (Isize direction = 0; direction < SimulationControl::kDimension; direction++) {
              shared_flux(component * SimulationControl::kDimension + direction, work_item.local_thread_) =
                  local_flux(component, direction);
            }
          }
          if constexpr (SimulationControl::kSourceTerm != SourceTermEnum::None) {
            Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> local_source;
            const Device::VectorView<const Real, VolumeElementTrait::kQuadratureNumber>
                jacobian_determinant_multiply_weight =
                    jacobian_determinant_multiply_weight_array.view(work_item.element_index_, element_number);
            source_term.computeSourceQuadrature(quadrature_node_computational_variable, local_source,
                                                jacobian_determinant_multiply_weight(quadrature_index));
#pragma unroll
            for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
              shared_flux(kSharedFluxRows + component, work_item.local_thread_) = local_source(component);
            }
          }
        }
        work_item.barrier();
        const Isize tile_quadrature_count = (quadrature_base + kQuadratureTile <= VolumeElementTrait::kQuadratureNumber)
                                                ? kQuadratureTile
                                                : (VolumeElementTrait::kQuadratureNumber - quadrature_base);
        if (work_item.isValid()) {
          for (Isize local_quadrature = 0; local_quadrature < tile_quadrature_count; local_quadrature++) {
            const Isize quadrature_point = quadrature_base + local_quadrature;
            for (Isize direction = 0; direction < SimulationControl::kDimension; direction++) {
              const Isize gradient_row = quadrature_point * SimulationControl::kDimension + direction;
              Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> flux_values;
#pragma unroll
              for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
                flux_values(component) =
                    shared_flux(component * SimulationControl::kDimension + direction, local_quadrature);
              }
#pragma unroll
              for (Isize column_index = 0; column_index < kColumnsPerThread; column_index++) {
                const Isize basis_index = work_item.local_thread_ + column_index * WorkGroup::kThreadPerElement;
                if (basis_index < VolumeElementTrait::kBasisFunctionNumber) {
                  const Real gradient_basis = nodal_gradient_basis_function_transpose(basis_index, gradient_row);
#pragma unroll
                  for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
                    residual_accumulator(component, column_index) += flux_values(component) * gradient_basis;
                  }
                }
              }
            }
            if constexpr (SimulationControl::kSourceTerm != SourceTermEnum::None) {
              Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> source_values;
#pragma unroll
              for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
                source_values(component) = shared_flux(kSharedFluxRows + component, local_quadrature);
              }
#pragma unroll
              for (Isize column_index = 0; column_index < kColumnsPerThread; column_index++) {
                const Isize basis_index = work_item.local_thread_ + column_index * WorkGroup::kThreadPerElement;
                if (basis_index < VolumeElementTrait::kBasisFunctionNumber) {
                  const Real basis_value = nodal_basis_function(quadrature_point, basis_index);
#pragma unroll
                  for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
                    residual_accumulator(component, column_index) += source_values(component) * basis_value;
                  }
                }
              }
            }
          }
        }
        if (quadrature_base + kQuadratureTile < VolumeElementTrait::kQuadratureNumber) {
          work_item.barrier();
        }
      }
      if (work_item.isValid()) {
        const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber,
                                 VolumeElementTrait::kBasisFunctionNumber>
            variable_residual = variable_residual_array.view(work_item.element_index_, element_number);
        for (Isize column_index = 0; column_index < kColumnsPerThread; column_index++) {
          const Isize basis_index = work_item.local_thread_ + column_index * WorkGroup::kThreadPerElement;
          if (basis_index < VolumeElementTrait::kBasisFunctionNumber) {
            for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
              variable_residual(component, basis_index) = residual_accumulator(component, column_index);
            }
          }
        }
      }
    });
  });
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::computeVolumeQuadrature(
    const MeshDevice<SimulationControl>& mesh,
    [[maybe_unused]] const SourceTermDevice<SimulationControl>& source_term) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
        mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.computeVolumeElementQuadrature(volume_element_mesh, source_term);
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::computeVolumeElementGradientQuadrature(
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh) {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                    VolumeElementTrait::kBasisFunctionNumber>& volume_gradient_residual =
          this->variable_volume_gradient_residual_(i);
      volume_gradient_residual.setZero();
      for (Isize j = 0; j < VolumeElementTrait::kQuadratureNumber; j++) {
        Eigen::Vector<Real, SimulationControl::kConservedVariableNumber> quadrature_node_conserved_variable;
        Eigen::Matrix<Real, SimulationControl::kDimension, VolumeElementTrait::kBasisFunctionNumber>
            weighted_gradient_basis;
        VolumeElementVariable<VolumeElementTrait, SimulationControl>::get(volume_element_mesh, *this,
                                                                          quadrature_node_conserved_variable, i, j);
        const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>&
            jacobian_transpose_inverse_multiply_determinate_and_weight =
                volume_element_mesh.jacobian_transpose_inverse_multiply_determinate_and_weight_(i)(
                    Eigen::placeholders::all,
                    Eigen::seqN(j * SimulationControl::kDimension, Eigen::fix<SimulationControl::kDimension>));
        // Contract J^w * G once per quadrature point before scaling by U_c to avoid a (C*d) x (Q*d) buffer.
        weighted_gradient_basis.noalias() =
            jacobian_transpose_inverse_multiply_determinate_and_weight *
            volume_element_mesh.nodal_gradient_basis_function_(
                Eigen::seqN(j * SimulationControl::kDimension, Eigen::fix<SimulationControl::kDimension>),
                Eigen::placeholders::all);
        for (Isize k = 0; k < SimulationControl::kConservedVariableNumber; k++) {
          volume_gradient_residual(
              Eigen::seqN(k * SimulationControl::kDimension, Eigen::fix<SimulationControl::kDimension>),
              Eigen::placeholders::all) += quadrature_node_conserved_variable(k) * weighted_gradient_basis;
        }
      }
    }
  });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::computeVolumeGradientQuadrature(const Mesh<SimulationControl>& mesh) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
        mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.computeVolumeElementGradientQuadrature(volume_element_mesh);
  });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::computeVolumeElementGradientQuadrature(
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh) {
  if (this->number_ == 0) {
    return;
  }
  using WorkGroup = Device::VolumeWorkGroup<VolumeElementTrait::kBasisFunctionNumber>;
  constexpr Isize kQuadratureTile = WorkGroup::kThreadPerElement;
  constexpr Isize kColumnsPerThread = WorkGroup::getColumnsPerThread(VolumeElementTrait::kBasisFunctionNumber);
  using SharedConserved = Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber, kQuadratureTile,
                                               WorkGroup::kElementBlock>;
  using SharedJacobian = Device::SharedMatrix<Real, SimulationControl::kDimension * SimulationControl::kDimension,
                                              kQuadratureTile, WorkGroup::kElementBlock>;
  const Isize element_number = this->number_;
  const Device::DenseMatrixView<const Real, VolumeElementTrait::kQuadratureNumber,
                                VolumeElementTrait::kBasisFunctionNumber>
      nodal_basis_function = volume_element_mesh.nodal_basis_function_.view();
  const Device::DenseMatrixView<const Real, VolumeElementTrait::kBasisFunctionNumber,
                                VolumeElementTrait::kDimension * VolumeElementTrait::kQuadratureNumber>
      nodal_gradient_basis_function_transpose = volume_element_mesh.nodal_gradient_basis_function_transpose_.view();
  const Device::ArrayView<const Real, VolumeElementTrait::kDimension,
                          VolumeElementTrait::kDimension * VolumeElementTrait::kQuadratureNumber>
      jacobian_transpose_inverse_array =
          volume_element_mesh.jacobian_transpose_inverse_multiply_determinate_and_weight_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_basis_function_coefficient_array = this->variable_basis_function_coefficient_.view();
  const Device::ArrayView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                          VolumeElementTrait::kBasisFunctionNumber>
      variable_volume_gradient_residual_array = this->variable_volume_gradient_residual_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_conserved_buffer{sycl::range<1>{SharedConserved::kBufferSize}, cgh};
    sycl::local_accessor<Real, 1> shared_jacobian_buffer{sycl::range<1>{SharedJacobian::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(element_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, element_number};
      SharedConserved shared_conserved{shared_conserved_buffer, work_item.local_element_};
      SharedJacobian shared_jacobian{shared_jacobian_buffer, work_item.local_element_};
      Device::StaticMatrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                           kColumnsPerThread>
          residual_accumulator;
      residual_accumulator.setZero();
      for (Isize quadrature_base = 0; quadrature_base < VolumeElementTrait::kQuadratureNumber;
           quadrature_base += kQuadratureTile) {
        const Isize quadrature_index = quadrature_base + work_item.local_thread_;
        if (work_item.isValid() && quadrature_index < VolumeElementTrait::kQuadratureNumber) {
          Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> quadrature_node_conserved_variable;
          VolumeElementVariableDevice<VolumeElementTrait, SimulationControl>::get(
              nodal_basis_function, variable_basis_function_coefficient_array, element_number,
              quadrature_node_conserved_variable, work_item.element_index_, quadrature_index);
          for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
            shared_conserved(component, work_item.local_thread_) = quadrature_node_conserved_variable(component);
          }
          const Device::MatrixView<const Real, SimulationControl::kDimension, SimulationControl::kDimension>
              jacobian_transpose_inverse_multiply_determinate_and_weight = jacobian_transpose_inverse_array.slice(
                  work_item.element_index_, element_number, Device::Slice<SimulationControl::kDimension>::all(),
                  Device::Slice<SimulationControl::kDimension>::seqN(quadrature_index * SimulationControl::kDimension));
          for (Isize row = 0; row < SimulationControl::kDimension; row++) {
            for (Isize col = 0; col < SimulationControl::kDimension; col++) {
              shared_jacobian(row * SimulationControl::kDimension + col, work_item.local_thread_) =
                  jacobian_transpose_inverse_multiply_determinate_and_weight(row, col);
            }
          }
        }
        work_item.barrier();
        const Isize tile_quadrature_count = (quadrature_base + kQuadratureTile <= VolumeElementTrait::kQuadratureNumber)
                                                ? kQuadratureTile
                                                : (VolumeElementTrait::kQuadratureNumber - quadrature_base);
        if (work_item.isValid()) {
          for (Isize local_quadrature = 0; local_quadrature < tile_quadrature_count; local_quadrature++) {
            const Isize quadrature_point = quadrature_base + local_quadrature;
            Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> conserved_values;
#pragma unroll
            for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
              conserved_values(component) = shared_conserved(component, local_quadrature);
            }
            Device::StaticMatrix<Real, SimulationControl::kDimension, SimulationControl::kDimension> jacobian_weight;
#pragma unroll
            for (Isize row = 0; row < SimulationControl::kDimension; row++) {
#pragma unroll
              for (Isize col = 0; col < SimulationControl::kDimension; col++) {
                jacobian_weight(row, col) =
                    shared_jacobian(row * SimulationControl::kDimension + col, local_quadrature);
              }
            }
            // Contract J^w * G once per (q, n) before scaling by U_c to cut FP64 FMAs from C*d^2 to d^2 + C*d.
#pragma unroll
            for (Isize column_index = 0; column_index < kColumnsPerThread; column_index++) {
              const Isize basis_index = work_item.local_thread_ + column_index * WorkGroup::kThreadPerElement;
              if (basis_index < VolumeElementTrait::kBasisFunctionNumber) {
                Device::StaticVector<Real, SimulationControl::kDimension> gradient_basis;
#pragma unroll
                for (Isize direction = 0; direction < SimulationControl::kDimension; direction++) {
                  gradient_basis(direction) = nodal_gradient_basis_function_transpose(
                      basis_index, quadrature_point * SimulationControl::kDimension + direction);
                }
#pragma unroll
                for (Isize direction = 0; direction < SimulationControl::kDimension; direction++) {
                  Real weight = 0.0_r;
#pragma unroll
                  for (Isize col = 0; col < SimulationControl::kDimension; col++) {
                    weight += jacobian_weight(direction, col) * gradient_basis(col);
                  }
#pragma unroll
                  for (Isize component = 0; component < SimulationControl::kConservedVariableNumber; component++) {
                    residual_accumulator(component * SimulationControl::kDimension + direction, column_index) +=
                        conserved_values(component) * weight;
                  }
                }
              }
            }
          }
        }
        if (quadrature_base + kQuadratureTile < VolumeElementTrait::kQuadratureNumber) {
          work_item.barrier();
        }
      }
      if (work_item.isValid()) {
        const Device::MatrixView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                 VolumeElementTrait::kBasisFunctionNumber>
            volume_gradient_residual =
                variable_volume_gradient_residual_array.view(work_item.element_index_, element_number);
        for (Isize column_index = 0; column_index < kColumnsPerThread; column_index++) {
          const Isize basis_index = work_item.local_thread_ + column_index * WorkGroup::kThreadPerElement;
          if (basis_index < VolumeElementTrait::kBasisFunctionNumber) {
            for (Isize gradient_component = 0;
                 gradient_component < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
                 gradient_component++) {
              volume_gradient_residual(gradient_component, basis_index) =
                  residual_accumulator(gradient_component, column_index);
            }
          }
        }
      }
    });
  });
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::computeVolumeGradientQuadrature(
    const MeshDevice<SimulationControl>& mesh) {
  forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
    VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
        this->*getVolumeElement<VolumeElementTrait>();
    const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
        mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
    volume_element_solver.computeVolumeElementGradientQuadrature(volume_element_mesh);
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
[[nodiscard]] inline Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>>
AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::getVariableAdjacencyQuadrature(
    Solver<SimulationControl>& solver, const AdjacencyParent& parent, const Isize quadrature_node_sequence_in_parent) {
  return dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
      parent.gmsh_type_,
      [&]<typename VolumeElementTrait>()
          -> Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>> {
        VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
            solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
        return volume_element_solver.variable_adjacency_quadrature_(parent.index_)
            .col(quadrature_node_sequence_in_parent);
      });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::computeInteriorAdjacencyElementQuadrature(
    const Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, this->interior_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = i;
          const Isize right_rotation = AdjacencyElementTrait::kRotationNumber > 1
                                           ? adjacency_element_mesh.adjacency_right_rotation_(element_index)
                                           : 0;
          const std::array<int, AdjacencyElementTrait::kQuadratureNumber>& adjacency_element_quadrature_sequence =
              AdjacencyElementTrait::kRightQuadratureSequence[static_cast<Usize>(right_rotation)];
          const AdjacencyParent& left_parent = adjacency_element_mesh.left_parent_(element_index);
          const AdjacencyParent& right_parent = adjacency_element_mesh.right_parent_(element_index);
          const Isize left_adjacency_accumulate_quadrature_number =
              getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
          const Isize right_adjacency_accumulate_quadrature_number =
              getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(right_parent);
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
              left_conserved_variable;
          AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::get(mesh, solver, left_conserved_variable,
                                                                                  left_parent);
          Eigen::Matrix<Real, SimulationControl::kDimension, AdjacencyElementTrait::kQuadratureNumber>
              rotation_velocity;
          if (i >= this->interior_static_number_) {
            AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::getRotationVelocity(
                mesh, solver, rotation_velocity, left_parent);
          } else {
            rotation_velocity.setZero();
          }
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
              right_conserved_variable;
          AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::get(
              mesh, solver, right_conserved_variable, right_parent);
          [[maybe_unused]] Eigen::Matrix<Real,
                                         SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                         AdjacencyElementTrait::kQuadratureNumber> left_conserved_variable_gradient;
          [[maybe_unused]] Eigen::Matrix<Real,
                                         SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                         AdjacencyElementTrait::kQuadratureNumber> right_conserved_variable_gradient;
          if constexpr (IsNS<SimulationControl::kEquationModel>) {
            const Real stabilization_factor =
                SimulationControl::kViscousFlux == ViscousFluxEnum::BR2
                    ? getInteriorBR2StabilizationFactor<AdjacencyElementTrait, SimulationControl>(left_parent,
                                                                                                  right_parent)
                    : 1.0_r;
            AdjacencyElementVariableGradient<AdjacencyElementTrait, SimulationControl>::template get<
                SimulationControl::kViscousFlux>(mesh, solver, left_conserved_variable_gradient, left_parent,
                                                 stabilization_factor);
            AdjacencyElementVariableGradient<AdjacencyElementTrait, SimulationControl>::template get<
                SimulationControl::kViscousFlux>(mesh, solver, right_conserved_variable_gradient, right_parent,
                                                 stabilization_factor);
          }
          for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
            Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>
                left_quadrature_node_computational_variable;
            Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>
                right_quadrature_node_computational_variable;
            Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>
                quadrature_node_variable_adjacency_quadrature;
            const Isize right_quadrature_sequence =
                static_cast<Isize>(adjacency_element_quadrature_sequence[static_cast<Usize>(j)]);
            Variable<SimulationControl>::convertComputationalFromConserved(left_conserved_variable.col(j),
                                                                           left_quadrature_node_computational_variable);
            Variable<SimulationControl>::convertComputationalFromConserved(
                right_conserved_variable.col(right_quadrature_sequence), right_quadrature_node_computational_variable);
            const Eigen::Vector<Real, SimulationControl::kDimension>& normal_vector =
                adjacency_element_mesh.normal_vector_(element_index).col(j);
            const Real jacobian_determinant_multiply_weight =
                adjacency_element_mesh.jacobian_determinant_multiply_weight_(element_index)(j);
            quadrature_node_variable_adjacency_quadrature.setZero();
            ConvectiveFlux<SimulationControl>::addVariableInteriorAdjacencyQuadratureNormalFlux(
                normal_vector, rotation_velocity.col(j), left_conserved_variable.col(j),
                left_quadrature_node_computational_variable, right_conserved_variable.col(right_quadrature_sequence),
                right_quadrature_node_computational_variable, quadrature_node_variable_adjacency_quadrature,
                jacobian_determinant_multiply_weight);
            if constexpr (IsNS<SimulationControl::kEquationModel>) {
              Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
                  left_quadrature_node_primitive_variable_gradient;
              Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
                  right_quadrature_node_primitive_variable_gradient;
              VariableGradient<SimulationControl>::convertPrimitiveFromConserved(
                  left_quadrature_node_computational_variable, left_conserved_variable_gradient.col(j),
                  left_quadrature_node_primitive_variable_gradient);
              VariableGradient<SimulationControl>::convertPrimitiveFromConserved(
                  right_quadrature_node_computational_variable,
                  right_conserved_variable_gradient.col(right_quadrature_sequence),
                  right_quadrature_node_primitive_variable_gradient);
              ViscousFlux<SimulationControl>::minusVariableInteriorAdjacencyQuadratureNormalFlux(
                  normal_vector, left_quadrature_node_computational_variable,
                  left_quadrature_node_primitive_variable_gradient, right_quadrature_node_computational_variable,
                  right_quadrature_node_primitive_variable_gradient, quadrature_node_variable_adjacency_quadrature,
                  jacobian_determinant_multiply_weight);
            }
            Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>>
                left_quadrature_node_variable_adjacency_quadrature = this->getVariableAdjacencyQuadrature(
                    solver, left_parent, left_adjacency_accumulate_quadrature_number + j);
            Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>>
                right_quadrature_node_variable_adjacency_quadrature = this->getVariableAdjacencyQuadrature(
                    solver, right_parent, right_adjacency_accumulate_quadrature_number + right_quadrature_sequence);
            left_quadrature_node_variable_adjacency_quadrature = quadrature_node_variable_adjacency_quadrature;
            right_quadrature_node_variable_adjacency_quadrature = -quadrature_node_variable_adjacency_quadrature;
          }
        }
      });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::computeBoundaryAdjacencyElementQuadrature(
    const Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, this->boundary_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = i + this->interior_number_;
          const AdjacencyParent& left_parent = adjacency_element_mesh.left_parent_(element_index);
          const Isize left_adjacency_accumulate_quadrature_number =
              getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
          const BoundaryConditionEnum boundary_condition_type =
              adjacency_element_mesh.boundary_condition_type_(element_index);
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
              left_conserved_variable;
          AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::get(mesh, solver, left_conserved_variable,
                                                                                  left_parent);
          Eigen::Matrix<Real, SimulationControl::kDimension, AdjacencyElementTrait::kQuadratureNumber>
              rotation_velocity;
          if (i >= this->boundary_static_number_) {
            AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::getRotationVelocity(
                mesh, solver, rotation_velocity, left_parent);
          } else {
            rotation_velocity.setZero();
          }
          [[maybe_unused]] Eigen::Matrix<Real,
                                         SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                         AdjacencyElementTrait::kQuadratureNumber> left_conserved_variable_gradient;
          if constexpr (IsNS<SimulationControl::kEquationModel>) {
            const Real stabilization_factor =
                SimulationControl::kViscousFlux == ViscousFluxEnum::BR2
                    ? static_cast<Real>(
                          getAdjacencyParentFaceNumber<AdjacencyElementTrait, SimulationControl>(left_parent))
                    : 1.0_r;
            AdjacencyElementVariableGradient<AdjacencyElementTrait, SimulationControl>::template get<
                SimulationControl::kViscousFlux>(mesh, solver, left_conserved_variable_gradient, left_parent,
                                                 stabilization_factor);
          }
          for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
            Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>
                left_quadrature_node_computational_variable;
            Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>
                boundary_quadrature_node_computational_variable;
            Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>
                quadrature_node_variable_adjacency_quadrature;
            Variable<SimulationControl>::convertComputationalFromConserved(left_conserved_variable.col(j),
                                                                           left_quadrature_node_computational_variable);
            const Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>&
                right_quadrature_node_computational_variable =
                    this->boundary_dummy_right_computational_variable_(i).col(j);  // the index use i not element_index
            const Eigen::Vector<Real, SimulationControl::kDimension>& normal_vector =
                adjacency_element_mesh.normal_vector_(element_index).col(j);
            const Real jacobian_determinant_multiply_weight =
                adjacency_element_mesh.jacobian_determinant_multiply_weight_(element_index)(j);
            quadrature_node_variable_adjacency_quadrature.setZero();
            ConvectiveFlux<SimulationControl>::addVariableBoundaryAdjacencyQuadratureNormalFlux(
                normal_vector, rotation_velocity.col(j), left_quadrature_node_computational_variable,
                right_quadrature_node_computational_variable, boundary_quadrature_node_computational_variable,
                quadrature_node_variable_adjacency_quadrature, boundary_condition_type,
                jacobian_determinant_multiply_weight);
            if constexpr (IsNS<SimulationControl::kEquationModel>) {
              Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
                  left_quadrature_node_primitive_variable_gradient;
              VariableGradient<SimulationControl>::convertPrimitiveFromConserved(
                  left_quadrature_node_computational_variable, left_conserved_variable_gradient.col(j),
                  left_quadrature_node_primitive_variable_gradient);
              ViscousFlux<SimulationControl>::minusVariableBoundaryAdjacencyQuadratureNormalFlux(
                  normal_vector, left_quadrature_node_computational_variable,
                  left_quadrature_node_primitive_variable_gradient, boundary_quadrature_node_computational_variable,
                  quadrature_node_variable_adjacency_quadrature, boundary_condition_type,
                  jacobian_determinant_multiply_weight);
            }
            Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>>
                left_quadrature_node_variable_adjacency_quadrature = this->getVariableAdjacencyQuadrature(
                    solver, left_parent, left_adjacency_accumulate_quadrature_number + j);
            left_quadrature_node_variable_adjacency_quadrature = quadrature_node_variable_adjacency_quadrature;
          }
        }
      });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::computeInterfaceAdjacencyElementQuadrature(
    const Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, 2 * this->interface_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = i + this->interior_number_ + this->boundary_number_;
          const AdjacencyParent& left_parent = adjacency_element_mesh.left_parent_(element_index);
          const Isize left_adjacency_accumulate_quadrature_number =
              getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
              left_conserved_variable;
          AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::get(mesh, solver, left_conserved_variable,
                                                                                  left_parent);
          Eigen::Matrix<Real, SimulationControl::kDimension, AdjacencyElementTrait::kQuadratureNumber>
              rotation_velocity;
          if (i >= this->interface_number_) {
            AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::getRotationVelocity(
                mesh, solver, rotation_velocity, left_parent);
          } else {
            rotation_velocity.setZero();
          }
          [[maybe_unused]] Eigen::Matrix<Real,
                                         SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                         AdjacencyElementTrait::kQuadratureNumber> left_conserved_variable_gradient;
          if constexpr (IsNS<SimulationControl::kEquationModel>) {
            AdjacencyElementVariableGradient<AdjacencyElementTrait, SimulationControl>::template get<
                SimulationControl::kViscousFlux>(mesh, solver, left_conserved_variable_gradient, left_parent,
                                                 getInterfaceBR2StabilizationFactor<SimulationControl>());
          }
          for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
            Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>
                left_quadrature_node_computational_variable;
            Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>
                right_quadrature_node_computational_variable;
            Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>
                quadrature_node_variable_adjacency_quadrature;
            const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>&
                right_quadrature_node_conserved_variable =
                    this->interface_right_conserved_variable_(i).col(j);  // the index use i not element_index
            Variable<SimulationControl>::convertComputationalFromConserved(left_conserved_variable.col(j),
                                                                           left_quadrature_node_computational_variable);
            Variable<SimulationControl>::convertComputationalFromConserved(
                right_quadrature_node_conserved_variable, right_quadrature_node_computational_variable);
            const Eigen::Vector<Real, SimulationControl::kDimension>& normal_vector =
                adjacency_element_mesh.normal_vector_(element_index).col(j);
            const Real jacobian_determinant_multiply_weight =
                adjacency_element_mesh.jacobian_determinant_multiply_weight_(element_index)(j);
            quadrature_node_variable_adjacency_quadrature.setZero();
            ConvectiveFlux<SimulationControl>::addVariableInteriorAdjacencyQuadratureNormalFlux(
                normal_vector, rotation_velocity.col(j), left_conserved_variable.col(j),
                left_quadrature_node_computational_variable, right_quadrature_node_conserved_variable,
                right_quadrature_node_computational_variable, quadrature_node_variable_adjacency_quadrature,
                jacobian_determinant_multiply_weight);
            if constexpr (IsNS<SimulationControl::kEquationModel>) {
              const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>&
                  right_quadrature_node_conserved_variable_gradient =
                      this->interface_right_conserved_variable_gradient_(i).col(
                          j);  // the index use i not element_index
              Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
                  left_quadrature_node_primitive_variable_gradient;
              Eigen::Vector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
                  right_quadrature_node_primitive_variable_gradient;
              VariableGradient<SimulationControl>::convertPrimitiveFromConserved(
                  left_quadrature_node_computational_variable, left_conserved_variable_gradient.col(j),
                  left_quadrature_node_primitive_variable_gradient);
              VariableGradient<SimulationControl>::convertPrimitiveFromConserved(
                  right_quadrature_node_computational_variable, right_quadrature_node_conserved_variable_gradient,
                  right_quadrature_node_primitive_variable_gradient);
              ViscousFlux<SimulationControl>::minusVariableInteriorAdjacencyQuadratureNormalFlux(
                  normal_vector, left_quadrature_node_computational_variable,
                  left_quadrature_node_primitive_variable_gradient, right_quadrature_node_computational_variable,
                  right_quadrature_node_primitive_variable_gradient, quadrature_node_variable_adjacency_quadrature,
                  jacobian_determinant_multiply_weight);
            }
            Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>>
                left_quadrature_node_variable_adjacency_quadrature = this->getVariableAdjacencyQuadrature(
                    solver, left_parent, left_adjacency_accumulate_quadrature_number + j);
            left_quadrature_node_variable_adjacency_quadrature = quadrature_node_variable_adjacency_quadrature;
          }
        }
      });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::computeAdjacencyQuadrature(const Mesh<SimulationControl>& mesh) {
  forEachAdjacencyElementType<SimulationControl>([&]<typename AdjacencyElementTrait>() -> void {
    AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>& adjacency_element_solver =
        this->*getAdjacencyElement<AdjacencyElementTrait>();
    adjacency_element_solver.computeInteriorAdjacencyElementQuadrature(mesh, *this);
    adjacency_element_solver.computeBoundaryAdjacencyElementQuadrature(mesh, *this);
    if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line ||
                  AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
      adjacency_element_solver.computeInterfaceAdjacencyElementQuadrature(mesh, *this);
    }
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::computeInteriorAdjacencyElementQuadrature(
    const MeshDevice<SimulationControl>& mesh, SolverDevice<SimulationControl>& solver) {
  if (this->interior_number_ == 0) {
    return;
  }
  const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  using SharedBufferMatrix =
      Device::SharedMatrix<Real, getAdjacencySharedRowNumber<SimulationControl>(),
                           AdjacencyElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize interior_number = this->interior_number_;
  const Isize interior_static_number = this->interior_static_number_;
  const Isize interior_rotate_number = this->interior_rotate_number_;
  const Isize adjacency_element_number = adjacency_element_mesh.number_;
  const Device::ArrayView<const AdjacencyParent> left_parent_array = adjacency_element_mesh.left_parent_.view();
  const Device::ArrayView<const AdjacencyParent> right_parent_array = adjacency_element_mesh.right_parent_.view();
  const Device::ArrayView<const Isize> adjacency_right_rotation_array =
      adjacency_element_mesh.adjacency_right_rotation_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>
      normal_vector_array = adjacency_element_mesh.normal_vector_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kQuadratureNumber>
      jacobian_determinant_multiply_weight_array = adjacency_element_mesh.jacobian_determinant_multiply_weight_.view();
  const AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl> parent_pack =
      AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl>::make(mesh, solver);
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_buffer{sycl::range<1>{SharedBufferMatrix::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(interior_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, interior_number};
      const Isize element_index = work_item.element_index_;
      const Isize quadrature_index = work_item.local_thread_;
      const bool valid_element = work_item.isValid();
      const bool valid_quadrature = valid_element && (quadrature_index < AdjacencyElementTrait::kQuadratureNumber);
      const AdjacencyParent left_parent = valid_element ? left_parent_array(element_index) : AdjacencyParent{};
      const AdjacencyParent right_parent = valid_element ? right_parent_array(element_index) : AdjacencyParent{};
      Isize right_quadrature_sequence = 0;
      if (valid_quadrature) {
        const Isize right_rotation =
            AdjacencyElementTrait::kRotationNumber > 1 ? adjacency_right_rotation_array(element_index) : 0;
        right_quadrature_sequence =
            static_cast<Isize>(AdjacencyElementTrait::kRightQuadratureSequence[static_cast<Usize>(right_rotation)]
                                                                              [static_cast<Usize>(quadrature_index)]);
      }
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> left_quadrature_node_conserved_variable;
      AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolate(
          parent_pack, work_item, shared_buffer, left_quadrature_node_conserved_variable, left_parent, quadrature_index,
          valid_quadrature);

      Device::StaticVector<Real, SimulationControl::kDimension> quadrature_node_rotation_velocity;
      const Isize group_end = (static_cast<Isize>(index.get_group_linear_id()) + 1) * WorkGroup::kElementBlock;
      // Keep the condition workgroup-uniform because loadAndInterpolateRotationVelocity calls a group barrier.
      if (interior_rotate_number > 0 && group_end > interior_static_number) {
        AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolateRotationVelocity(
            parent_pack, work_item, shared_buffer, quadrature_node_rotation_velocity, left_parent, quadrature_index,
            valid_quadrature);
      } else if (valid_quadrature) {
        quadrature_node_rotation_velocity.setZero();
      }
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> right_quadrature_node_conserved_variable;
      AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolate(
          parent_pack, work_item, shared_buffer, right_quadrature_node_conserved_variable, right_parent,
          right_quadrature_sequence, valid_quadrature);

      [[maybe_unused]] Device::StaticVector<Real,
                                            SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
          left_quadrature_node_conserved_variable_gradient;
      [[maybe_unused]] Device::StaticVector<Real,
                                            SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
          right_quadrature_node_conserved_variable_gradient;
      if constexpr (IsNS<SimulationControl::kEquationModel>) {
        const Real stabilization_factor =
            SimulationControl::kViscousFlux == ViscousFluxEnum::BR2
                ? getInteriorBR2StabilizationFactor<AdjacencyElementTrait, SimulationControl>(left_parent, right_parent)
                : 1.0_r;
        AdjacencyElementVariableGradientDevice<AdjacencyElementTrait, SimulationControl>::template loadAndInterpolate<
            SimulationControl::kViscousFlux>(parent_pack, work_item, shared_buffer,
                                             left_quadrature_node_conserved_variable_gradient, left_parent,
                                             quadrature_index, valid_quadrature, stabilization_factor);
        AdjacencyElementVariableGradientDevice<AdjacencyElementTrait, SimulationControl>::template loadAndInterpolate<
            SimulationControl::kViscousFlux>(parent_pack, work_item, shared_buffer,
                                             right_quadrature_node_conserved_variable_gradient, right_parent,
                                             right_quadrature_sequence, valid_quadrature, stabilization_factor);
      }
      if (valid_quadrature) {
        Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
            left_quadrature_node_computational_variable;
        Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
            right_quadrature_node_computational_variable;
        VariableDevice<SimulationControl>::convertComputationalFromConserved(
            left_quadrature_node_conserved_variable, left_quadrature_node_computational_variable);
        VariableDevice<SimulationControl>::convertComputationalFromConserved(
            right_quadrature_node_conserved_variable, right_quadrature_node_computational_variable);
        const Device::VectorView<const Real, SimulationControl::kDimension> normal_vector = normal_vector_array.slice(
            element_index, adjacency_element_number, Device::Slice<SimulationControl::kDimension>::all(),
            Device::Slice<1>::seqN(quadrature_index));
        const Real jacobian_determinant_multiply_weight =
            jacobian_determinant_multiply_weight_array.view(element_index, adjacency_element_number)(quadrature_index);
        Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>
            quadrature_node_variable_adjacency_quadrature;
        quadrature_node_variable_adjacency_quadrature.setZero();
        ConvectiveFluxDevice<SimulationControl>::addVariableInteriorAdjacencyQuadratureNormalFlux(
            normal_vector, quadrature_node_rotation_velocity, left_quadrature_node_conserved_variable,
            left_quadrature_node_computational_variable, right_quadrature_node_conserved_variable,
            right_quadrature_node_computational_variable, quadrature_node_variable_adjacency_quadrature,
            jacobian_determinant_multiply_weight);
        if constexpr (IsNS<SimulationControl::kEquationModel>) {
          Device::StaticVector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
              left_quadrature_node_primitive_variable_gradient;
          Device::StaticVector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
              right_quadrature_node_primitive_variable_gradient;
          VariableGradientDevice<SimulationControl>::convertPrimitiveFromConserved(
              left_quadrature_node_computational_variable, left_quadrature_node_conserved_variable_gradient,
              left_quadrature_node_primitive_variable_gradient);
          VariableGradientDevice<SimulationControl>::convertPrimitiveFromConserved(
              right_quadrature_node_computational_variable, right_quadrature_node_conserved_variable_gradient,
              right_quadrature_node_primitive_variable_gradient);
          ViscousFluxDevice<SimulationControl>::minusVariableInteriorAdjacencyQuadratureNormalFlux(
              normal_vector, left_quadrature_node_computational_variable,
              left_quadrature_node_primitive_variable_gradient, right_quadrature_node_computational_variable,
              right_quadrature_node_primitive_variable_gradient, quadrature_node_variable_adjacency_quadrature,
              jacobian_determinant_multiply_weight);
        }
        const Isize left_adjacency_accumulate_quadrature_number =
            getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
        const Isize right_adjacency_accumulate_quadrature_number =
            getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(right_parent);
        const Device::VectorView<Real, SimulationControl::kConservedVariableNumber>
            left_quadrature_node_variable_adjacency_quadrature = parent_pack.getVariableAdjacencyQuadrature(
                left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
        const Device::VectorView<Real, SimulationControl::kConservedVariableNumber>
            right_quadrature_node_variable_adjacency_quadrature = parent_pack.getVariableAdjacencyQuadrature(
                right_parent, right_adjacency_accumulate_quadrature_number + right_quadrature_sequence);
        for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
          left_quadrature_node_variable_adjacency_quadrature(m) = quadrature_node_variable_adjacency_quadrature(m);
          right_quadrature_node_variable_adjacency_quadrature(m) = -quadrature_node_variable_adjacency_quadrature(m);
        }
      }
    });
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::computeBoundaryAdjacencyElementQuadrature(
    const MeshDevice<SimulationControl>& mesh, SolverDevice<SimulationControl>& solver) {
  if (this->boundary_number_ == 0) {
    return;
  }
  const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  using SharedBufferMatrix =
      Device::SharedMatrix<Real, getAdjacencySharedRowNumber<SimulationControl>(),
                           AdjacencyElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize boundary_number = this->boundary_number_;
  const Isize interior_number = this->interior_number_;
  const Isize boundary_static_number = this->boundary_static_number_;
  const Isize boundary_rotate_number = this->boundary_rotate_number_;
  const Isize adjacency_element_number = adjacency_element_mesh.number_;
  const Device::ArrayView<const AdjacencyParent> left_parent_array = adjacency_element_mesh.left_parent_.view();
  const Device::ArrayView<const BoundaryConditionEnum> boundary_condition_type_array =
      adjacency_element_mesh.boundary_condition_type_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>
      normal_vector_array = adjacency_element_mesh.normal_vector_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kQuadratureNumber>
      jacobian_determinant_multiply_weight_array = adjacency_element_mesh.jacobian_determinant_multiply_weight_.view();
  const Device::ArrayView<const Real, SimulationControl::kComputationalVariableNumber,
                          AdjacencyElementTrait::kQuadratureNumber>
      boundary_dummy_right_computational_variable_array = this->boundary_dummy_right_computational_variable_.view();
  const AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl> parent_pack =
      AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl>::make(mesh, solver);
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_buffer{sycl::range<1>{SharedBufferMatrix::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(boundary_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, boundary_number};
      const Isize boundary_index = work_item.element_index_;
      const Isize element_index = boundary_index + interior_number;
      const Isize quadrature_index = work_item.local_thread_;
      const bool valid_element = work_item.isValid();
      const bool valid_quadrature = valid_element && (quadrature_index < AdjacencyElementTrait::kQuadratureNumber);
      const AdjacencyParent left_parent = valid_element ? left_parent_array(element_index) : AdjacencyParent{};
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> left_quadrature_node_conserved_variable;
      AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolate(
          parent_pack, work_item, shared_buffer, left_quadrature_node_conserved_variable, left_parent, quadrature_index,
          valid_quadrature);
      Device::StaticVector<Real, SimulationControl::kDimension> quadrature_node_rotation_velocity;
      const Isize group_end = (static_cast<Isize>(index.get_group_linear_id()) + 1) * WorkGroup::kElementBlock;
      // Keep the condition workgroup-uniform because loadAndInterpolateRotationVelocity calls a group barrier.
      if (boundary_rotate_number > 0 && group_end > boundary_static_number) {
        AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolateRotationVelocity(
            parent_pack, work_item, shared_buffer, quadrature_node_rotation_velocity, left_parent, quadrature_index,
            valid_quadrature);
      } else if (valid_quadrature) {
        quadrature_node_rotation_velocity.setZero();
      }
      [[maybe_unused]] Device::StaticVector<Real,
                                            SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
          left_quadrature_node_conserved_variable_gradient;
      if constexpr (IsNS<SimulationControl::kEquationModel>) {
        const Real stabilization_factor =
            SimulationControl::kViscousFlux == ViscousFluxEnum::BR2
                ? static_cast<Real>(getAdjacencyParentFaceNumber<AdjacencyElementTrait, SimulationControl>(left_parent))
                : 1.0_r;
        AdjacencyElementVariableGradientDevice<AdjacencyElementTrait, SimulationControl>::template loadAndInterpolate<
            SimulationControl::kViscousFlux>(parent_pack, work_item, shared_buffer,
                                             left_quadrature_node_conserved_variable_gradient, left_parent,
                                             quadrature_index, valid_quadrature, stabilization_factor);
      }
      if (valid_quadrature) {
        Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
            left_quadrature_node_computational_variable;
        Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
            boundary_quadrature_node_computational_variable;
        VariableDevice<SimulationControl>::convertComputationalFromConserved(
            left_quadrature_node_conserved_variable, left_quadrature_node_computational_variable);
        const Device::VectorView<const Real, SimulationControl::kComputationalVariableNumber>
            boundary_dummy_right_computational_variable = boundary_dummy_right_computational_variable_array.slice(
                boundary_index, boundary_number, Device::Slice<SimulationControl::kComputationalVariableNumber>::all(),
                Device::Slice<1>::seqN(quadrature_index));
        Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
            right_quadrature_node_computational_variable;
        for (Isize m = 0; m < SimulationControl::kComputationalVariableNumber; m++) {
          right_quadrature_node_computational_variable(m) = boundary_dummy_right_computational_variable(m);
        }
        const BoundaryConditionEnum boundary_condition_type = boundary_condition_type_array(element_index);
        const Device::VectorView<const Real, SimulationControl::kDimension> normal_vector = normal_vector_array.slice(
            element_index, adjacency_element_number, Device::Slice<SimulationControl::kDimension>::all(),
            Device::Slice<1>::seqN(quadrature_index));
        const Real jacobian_determinant_multiply_weight =
            jacobian_determinant_multiply_weight_array.view(element_index, adjacency_element_number)(quadrature_index);
        Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>
            quadrature_node_variable_adjacency_quadrature;
        quadrature_node_variable_adjacency_quadrature.setZero();
        ConvectiveFluxDevice<SimulationControl>::addVariableBoundaryAdjacencyQuadratureNormalFlux(
            normal_vector, quadrature_node_rotation_velocity, left_quadrature_node_computational_variable,
            right_quadrature_node_computational_variable, boundary_quadrature_node_computational_variable,
            quadrature_node_variable_adjacency_quadrature, boundary_condition_type,
            jacobian_determinant_multiply_weight);
        if constexpr (IsNS<SimulationControl::kEquationModel>) {
          Device::StaticVector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
              left_quadrature_node_primitive_variable_gradient;
          VariableGradientDevice<SimulationControl>::convertPrimitiveFromConserved(
              left_quadrature_node_computational_variable, left_quadrature_node_conserved_variable_gradient,
              left_quadrature_node_primitive_variable_gradient);
          ViscousFluxDevice<SimulationControl>::minusVariableBoundaryAdjacencyQuadratureNormalFlux(
              normal_vector, left_quadrature_node_computational_variable,
              left_quadrature_node_primitive_variable_gradient, boundary_quadrature_node_computational_variable,
              quadrature_node_variable_adjacency_quadrature, boundary_condition_type,
              jacobian_determinant_multiply_weight);
        }
        const Isize left_adjacency_accumulate_quadrature_number =
            getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
        const Device::VectorView<Real, SimulationControl::kConservedVariableNumber>
            left_quadrature_node_variable_adjacency_quadrature = parent_pack.getVariableAdjacencyQuadrature(
                left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
        for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
          left_quadrature_node_variable_adjacency_quadrature(m) = quadrature_node_variable_adjacency_quadrature(m);
        }
      }
    });
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::computeInterfaceAdjacencyElementQuadrature(
    const MeshDevice<SimulationControl>& mesh, SolverDevice<SimulationControl>& solver) {
  if (this->interface_number_ == 0) {
    return;
  }
  const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  using SharedBufferMatrix =
      Device::SharedMatrix<Real, getAdjacencySharedRowNumber<SimulationControl>(),
                           AdjacencyElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize interface_number = this->interface_number_;
  const Isize total_interface_number = 2 * this->interface_number_;
  const Isize interface_element_offset = this->interior_number_ + this->boundary_number_;
  const Isize adjacency_element_number = adjacency_element_mesh.number_;
  const Device::ArrayView<const AdjacencyParent> left_parent_array = adjacency_element_mesh.left_parent_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>
      normal_vector_array = adjacency_element_mesh.normal_vector_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kQuadratureNumber>
      jacobian_determinant_multiply_weight_array = adjacency_element_mesh.jacobian_determinant_multiply_weight_.view();
  const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber,
                          AdjacencyElementTrait::kQuadratureNumber>
      interface_right_conserved_variable_array = this->interface_right_conserved_variable_.view();
  [[maybe_unused]] Device::ArrayView<
      const Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
      AdjacencyElementTrait::kQuadratureNumber> interface_right_conserved_variable_gradient_array;
  if constexpr (IsNS<SimulationControl::kEquationModel>) {
    interface_right_conserved_variable_gradient_array = this->interface_right_conserved_variable_gradient_.view();
  }
  const AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl> parent_pack =
      AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl>::make(mesh, solver);
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_buffer{sycl::range<1>{SharedBufferMatrix::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(total_interface_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, total_interface_number};
      const Isize interface_index = work_item.element_index_;
      const Isize element_index = interface_index + interface_element_offset;
      const Isize quadrature_index = work_item.local_thread_;
      const bool valid_element = work_item.isValid();
      const bool valid_quadrature = valid_element && (quadrature_index < AdjacencyElementTrait::kQuadratureNumber);
      const AdjacencyParent left_parent = valid_element ? left_parent_array(element_index) : AdjacencyParent{};
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> left_quadrature_node_conserved_variable;
      AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolate(
          parent_pack, work_item, shared_buffer, left_quadrature_node_conserved_variable, left_parent, quadrature_index,
          valid_quadrature);
      Device::StaticVector<Real, SimulationControl::kDimension> quadrature_node_rotation_velocity;
      const Isize group_end = (static_cast<Isize>(index.get_group_linear_id()) + 1) * WorkGroup::kElementBlock;
      // Keep the condition workgroup-uniform because loadAndInterpolateRotationVelocity calls a group barrier.
      if (group_end > interface_number) {
        AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolateRotationVelocity(
            parent_pack, work_item, shared_buffer, quadrature_node_rotation_velocity, left_parent, quadrature_index,
            valid_quadrature);
      } else if (valid_quadrature) {
        quadrature_node_rotation_velocity.setZero();
      }
      [[maybe_unused]] Device::StaticVector<Real,
                                            SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
          left_quadrature_node_conserved_variable_gradient;
      if constexpr (IsNS<SimulationControl::kEquationModel>) {
        AdjacencyElementVariableGradientDevice<AdjacencyElementTrait, SimulationControl>::template loadAndInterpolate<
            SimulationControl::kViscousFlux>(
            parent_pack, work_item, shared_buffer, left_quadrature_node_conserved_variable_gradient, left_parent,
            quadrature_index, valid_quadrature, getInterfaceBR2StabilizationFactor<SimulationControl>());
      }
      if (valid_quadrature) {
        const Device::VectorView<const Real, SimulationControl::kConservedVariableNumber>
            interface_right_conserved_variable = interface_right_conserved_variable_array.slice(
                interface_index, total_interface_number,
                Device::Slice<SimulationControl::kConservedVariableNumber>::all(),
                Device::Slice<1>::seqN(quadrature_index));
        Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>
            right_quadrature_node_conserved_variable;
        for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
          right_quadrature_node_conserved_variable(m) = interface_right_conserved_variable(m);
        }
        Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
            left_quadrature_node_computational_variable;
        Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
            right_quadrature_node_computational_variable;
        VariableDevice<SimulationControl>::convertComputationalFromConserved(
            left_quadrature_node_conserved_variable, left_quadrature_node_computational_variable);
        VariableDevice<SimulationControl>::convertComputationalFromConserved(
            right_quadrature_node_conserved_variable, right_quadrature_node_computational_variable);
        const Device::VectorView<const Real, SimulationControl::kDimension> normal_vector = normal_vector_array.slice(
            element_index, adjacency_element_number, Device::Slice<SimulationControl::kDimension>::all(),
            Device::Slice<1>::seqN(quadrature_index));
        const Real jacobian_determinant_multiply_weight =
            jacobian_determinant_multiply_weight_array.view(element_index, adjacency_element_number)(quadrature_index);
        Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>
            quadrature_node_variable_adjacency_quadrature;
        quadrature_node_variable_adjacency_quadrature.setZero();
        ConvectiveFluxDevice<SimulationControl>::addVariableInteriorAdjacencyQuadratureNormalFlux(
            normal_vector, quadrature_node_rotation_velocity, left_quadrature_node_conserved_variable,
            left_quadrature_node_computational_variable, right_quadrature_node_conserved_variable,
            right_quadrature_node_computational_variable, quadrature_node_variable_adjacency_quadrature,
            jacobian_determinant_multiply_weight);
        if constexpr (IsNS<SimulationControl::kEquationModel>) {
          const Device::VectorView<const Real,
                                   SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
              interface_right_conserved_variable_gradient = interface_right_conserved_variable_gradient_array.slice(
                  interface_index, total_interface_number,
                  Device::Slice<SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>::all(),
                  Device::Slice<1>::seqN(quadrature_index));
          Device::StaticVector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
              right_quadrature_node_conserved_variable_gradient;
          for (Isize m = 0; m < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension; m++) {
            right_quadrature_node_conserved_variable_gradient(m) = interface_right_conserved_variable_gradient(m);
          }
          Device::StaticVector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
              left_quadrature_node_primitive_variable_gradient;
          Device::StaticVector<Real, SimulationControl::kPrimitiveVariableNumber * SimulationControl::kDimension>
              right_quadrature_node_primitive_variable_gradient;
          VariableGradientDevice<SimulationControl>::convertPrimitiveFromConserved(
              left_quadrature_node_computational_variable, left_quadrature_node_conserved_variable_gradient,
              left_quadrature_node_primitive_variable_gradient);
          VariableGradientDevice<SimulationControl>::convertPrimitiveFromConserved(
              right_quadrature_node_computational_variable, right_quadrature_node_conserved_variable_gradient,
              right_quadrature_node_primitive_variable_gradient);
          ViscousFluxDevice<SimulationControl>::minusVariableInteriorAdjacencyQuadratureNormalFlux(
              normal_vector, left_quadrature_node_computational_variable,
              left_quadrature_node_primitive_variable_gradient, right_quadrature_node_computational_variable,
              right_quadrature_node_primitive_variable_gradient, quadrature_node_variable_adjacency_quadrature,
              jacobian_determinant_multiply_weight);
        }
        const Isize left_adjacency_accumulate_quadrature_number =
            getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
        const Device::VectorView<Real, SimulationControl::kConservedVariableNumber>
            left_quadrature_node_variable_adjacency_quadrature = parent_pack.getVariableAdjacencyQuadrature(
                left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
        for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
          left_quadrature_node_variable_adjacency_quadrature(m) = quadrature_node_variable_adjacency_quadrature(m);
        }
      }
    });
  });
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::computeAdjacencyQuadrature(const MeshDevice<SimulationControl>& mesh) {
  forEachAdjacencyElementType<SimulationControl>([&]<typename AdjacencyElementTrait>() -> void {
    AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>& adjacency_element_solver =
        this->*getAdjacencyElement<AdjacencyElementTrait>();
    adjacency_element_solver.computeInteriorAdjacencyElementQuadrature(mesh, *this);
    adjacency_element_solver.computeBoundaryAdjacencyElementQuadrature(mesh, *this);
    if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line ||
                  AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
      adjacency_element_solver.computeInterfaceAdjacencyElementQuadrature(mesh, *this);
    }
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
[[nodiscard]] inline Eigen::Ref<
    Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::getVariableVolumeGradientAdjacencyQuadrature(
    Solver<SimulationControl>& solver, const AdjacencyParent& parent, const Isize quadrature_node_sequence_in_parent) {
  return dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
      parent.gmsh_type_,
      [&]<typename VolumeElementTrait>()
          -> Eigen::Ref<
              Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>> {
        VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
            solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
        return volume_element_solver.variable_volume_gradient_adjacency_quadrature_(parent.index_)
            .col(quadrature_node_sequence_in_parent);
      });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
[[nodiscard]] inline Eigen::Ref<
    Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::getVariableInterfaceGradientAdjacencyQuadrature(
    Solver<SimulationControl>& solver, const AdjacencyParent& parent, const Isize quadrature_node_sequence_in_parent) {
  return dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
      parent.gmsh_type_,
      [&]<typename VolumeElementTrait>()
          -> Eigen::Ref<
              Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>> {
        VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
            solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
        return volume_element_solver.variable_interface_gradient_adjacency_quadrature_(parent.index_)
            .col(quadrature_node_sequence_in_parent);
      });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::computeInteriorAdjacencyElementGradientQuadrature(
    const Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, this->interior_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = i;
          const Isize right_rotation = AdjacencyElementTrait::kRotationNumber > 1
                                           ? adjacency_element_mesh.adjacency_right_rotation_(element_index)
                                           : 0;
          const std::array<int, AdjacencyElementTrait::kQuadratureNumber>& adjacency_element_quadrature_sequence =
              AdjacencyElementTrait::kRightQuadratureSequence[static_cast<Usize>(right_rotation)];
          const AdjacencyParent& left_parent = adjacency_element_mesh.left_parent_(element_index);
          const AdjacencyParent& right_parent = adjacency_element_mesh.right_parent_(element_index);
          const Isize left_adjacency_accumulate_quadrature_number =
              getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
          const Isize right_adjacency_accumulate_quadrature_number =
              getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(right_parent);
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
              left_conserved_variable;
          AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::get(mesh, solver, left_conserved_variable,
                                                                                  left_parent);
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
              right_conserved_variable;
          AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::get(
              mesh, solver, right_conserved_variable, right_parent);
          for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
            const Isize right_quadrature_sequence =
                static_cast<Isize>(adjacency_element_quadrature_sequence[static_cast<Usize>(j)]);
            const Eigen::Vector<Real, SimulationControl::kDimension>& normal_vector =
                adjacency_element_mesh.normal_vector_(element_index).col(j);
            const Real jacobian_determinant_multiply_weight =
                adjacency_element_mesh.jacobian_determinant_multiply_weight_(element_index)(j);
            Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
                left_quadrature_node_variable_volume_gradient_adjacency_quadrature =
                    this->getVariableVolumeGradientAdjacencyQuadrature(solver, left_parent,
                                                                       left_adjacency_accumulate_quadrature_number + j);
            Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
                right_quadrature_node_variable_volume_gradient_adjacency_quadrature =
                    this->getVariableVolumeGradientAdjacencyQuadrature(
                        solver, right_parent, right_adjacency_accumulate_quadrature_number + right_quadrature_sequence);
            GradientFlux<SimulationControl>::computeVariableGradientAdjacencyQuadratureNormalFlux(
                normal_vector, left_conserved_variable.col(j),
                left_quadrature_node_variable_volume_gradient_adjacency_quadrature,
                jacobian_determinant_multiply_weight);
            GradientFlux<SimulationControl>::computeVariableGradientAdjacencyQuadratureNormalFlux(
                normal_vector, right_conserved_variable.col(right_quadrature_sequence),
                right_quadrature_node_variable_volume_gradient_adjacency_quadrature,
                -jacobian_determinant_multiply_weight);
            if constexpr (IsNS<SimulationControl::kEquationModel>) {
              Eigen::Ref<
                  Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
                  left_quadrature_node_variable_interface_gradient_adjacency_quadrature =
                      this->getVariableInterfaceGradientAdjacencyQuadrature(
                          solver, left_parent, left_adjacency_accumulate_quadrature_number + j);
              Eigen::Ref<
                  Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
                  right_quadrature_node_variable_interface_gradient_adjacency_quadrature =
                      this->getVariableInterfaceGradientAdjacencyQuadrature(
                          solver, right_parent,
                          right_adjacency_accumulate_quadrature_number + right_quadrature_sequence);
              GradientFlux<SimulationControl>::computeVariableInterfaceGradientInteriorAdjacencyQuadratureNormalFlux(
                  normal_vector, left_conserved_variable.col(j),
                  right_conserved_variable.col(right_quadrature_sequence),
                  left_quadrature_node_variable_interface_gradient_adjacency_quadrature,
                  right_quadrature_node_variable_interface_gradient_adjacency_quadrature,
                  jacobian_determinant_multiply_weight);
            }
          }
        }
      });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::computeBoundaryAdjacencyElementGradientQuadrature(
    const Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, this->boundary_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = i + this->interior_number_;
          const AdjacencyParent& left_parent = adjacency_element_mesh.left_parent_(element_index);
          const Isize left_adjacency_accumulate_quadrature_number =
              getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
          const BoundaryConditionEnum boundary_condition_type =
              adjacency_element_mesh.boundary_condition_type_(element_index);
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
              left_conserved_variable;
          AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::get(mesh, solver, left_conserved_variable,
                                                                                  left_parent);
          [[maybe_unused]] Eigen::Matrix<Real, SimulationControl::kDimension, AdjacencyElementTrait::kQuadratureNumber>
              rotation_velocity;
          if constexpr (IsNS<SimulationControl::kEquationModel>) {
            if (i >= this->boundary_static_number_) {
              AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::getRotationVelocity(
                  mesh, solver, rotation_velocity, left_parent);
            } else {
              rotation_velocity.setZero();
            }
          }
          for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
            const Eigen::Vector<Real, SimulationControl::kDimension>& normal_vector =
                adjacency_element_mesh.normal_vector_(element_index).col(j);
            const Real jacobian_determinant_multiply_weight =
                adjacency_element_mesh.jacobian_determinant_multiply_weight_(element_index)(j);
            Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
                left_quadrature_node_variable_volume_gradient_adjacency_quadrature =
                    this->getVariableVolumeGradientAdjacencyQuadrature(solver, left_parent,
                                                                       left_adjacency_accumulate_quadrature_number + j);
            GradientFlux<SimulationControl>::computeVariableGradientAdjacencyQuadratureNormalFlux(
                normal_vector, left_conserved_variable.col(j),
                left_quadrature_node_variable_volume_gradient_adjacency_quadrature,
                jacobian_determinant_multiply_weight);
            if constexpr (IsNS<SimulationControl::kEquationModel>) {
              const Eigen::Vector<Real, SimulationControl::kComputationalVariableNumber>&
                  right_quadrature_node_computational_variable =
                      this->boundary_dummy_right_computational_variable_(i).col(j);
              Eigen::Ref<
                  Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
                  left_quadrature_node_variable_interface_gradient_adjacency_quadrature =
                      this->getVariableInterfaceGradientAdjacencyQuadrature(
                          solver, left_parent, left_adjacency_accumulate_quadrature_number + j);
              GradientFlux<SimulationControl>::computeVariableInterfaceGradientBoundaryAdjacencyQuadratureNormalFlux(
                  normal_vector, rotation_velocity.col(j), left_conserved_variable.col(j),
                  right_quadrature_node_computational_variable,
                  left_quadrature_node_variable_interface_gradient_adjacency_quadrature, boundary_condition_type,
                  jacobian_determinant_multiply_weight);
            }
          }
        }
      });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::computeInterfaceAdjacencyElementGradientQuadrature(
    const Mesh<SimulationControl>& mesh, Solver<SimulationControl>& solver) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, 2 * this->interface_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = i + this->interior_number_ + this->boundary_number_;
          const AdjacencyParent& left_parent = adjacency_element_mesh.left_parent_(element_index);
          const Isize left_adjacency_accumulate_quadrature_number =
              getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
          Eigen::Matrix<Real, SimulationControl::kConservedVariableNumber, AdjacencyElementTrait::kQuadratureNumber>
              left_conserved_variable;
          AdjacencyElementVariable<AdjacencyElementTrait, SimulationControl>::get(mesh, solver, left_conserved_variable,
                                                                                  left_parent);
          for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
            const Eigen::Vector<Real, SimulationControl::kDimension>& normal_vector =
                adjacency_element_mesh.normal_vector_(element_index).col(j);
            const Real jacobian_determinant_multiply_weight =
                adjacency_element_mesh.jacobian_determinant_multiply_weight_(element_index)(j);
            Eigen::Ref<Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
                left_quadrature_node_variable_volume_gradient_adjacency_quadrature =
                    this->getVariableVolumeGradientAdjacencyQuadrature(solver, left_parent,
                                                                       left_adjacency_accumulate_quadrature_number + j);
            GradientFlux<SimulationControl>::computeVariableGradientAdjacencyQuadratureNormalFlux(
                normal_vector, left_conserved_variable.col(j),
                left_quadrature_node_variable_volume_gradient_adjacency_quadrature,
                jacobian_determinant_multiply_weight);
            if constexpr (IsNS<SimulationControl::kEquationModel>) {
              const Eigen::Vector<Real, SimulationControl::kConservedVariableNumber>&
                  right_quadrature_node_conserved_variable = this->interface_right_conserved_variable_(i).col(j);
              Eigen::Ref<
                  Eigen::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
                  left_quadrature_node_variable_interface_gradient_adjacency_quadrature =
                      this->getVariableInterfaceGradientAdjacencyQuadrature(
                          solver, left_parent, left_adjacency_accumulate_quadrature_number + j);
              GradientFlux<SimulationControl>::computeVariableInterfaceGradientInteriorAdjacencyQuadratureNormalFlux(
                  normal_vector, left_conserved_variable.col(j), right_quadrature_node_conserved_variable,
                  left_quadrature_node_variable_interface_gradient_adjacency_quadrature,
                  left_quadrature_node_variable_interface_gradient_adjacency_quadrature,
                  jacobian_determinant_multiply_weight);
            }
          }
        }
      });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::computeAdjacencyGradientQuadrature(const Mesh<SimulationControl>& mesh) {
  forEachAdjacencyElementType<SimulationControl>([&]<typename AdjacencyElementTrait>() -> void {
    AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>& adjacency_element_solver =
        this->*getAdjacencyElement<AdjacencyElementTrait>();
    adjacency_element_solver.computeInteriorAdjacencyElementGradientQuadrature(mesh, *this);
    adjacency_element_solver.computeBoundaryAdjacencyElementGradientQuadrature(mesh, *this);
    if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line ||
                  AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
      adjacency_element_solver.computeInterfaceAdjacencyElementGradientQuadrature(mesh, *this);
    }
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::
    computeInteriorAdjacencyElementGradientQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                      SolverDevice<SimulationControl>& solver) {
  if (this->interior_number_ == 0) {
    return;
  }
  const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  using SharedConserved = Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber,
                                               AdjacencyElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize interior_number = this->interior_number_;
  const Isize adjacency_element_number = adjacency_element_mesh.number_;
  const Device::ArrayView<const AdjacencyParent> left_parent_array = adjacency_element_mesh.left_parent_.view();
  const Device::ArrayView<const AdjacencyParent> right_parent_array = adjacency_element_mesh.right_parent_.view();
  const Device::ArrayView<const Isize> adjacency_right_rotation_array =
      adjacency_element_mesh.adjacency_right_rotation_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>
      normal_vector_array = adjacency_element_mesh.normal_vector_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kQuadratureNumber>
      jacobian_determinant_multiply_weight_array = adjacency_element_mesh.jacobian_determinant_multiply_weight_.view();
  const AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl> parent_pack =
      AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl>::make(mesh, solver);
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_buffer{sycl::range<1>{SharedConserved::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(interior_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, interior_number};
      const Isize element_index = work_item.element_index_;
      const Isize quadrature_index = work_item.local_thread_;
      const bool valid_element = work_item.isValid();
      const bool valid_quadrature = valid_element && (quadrature_index < AdjacencyElementTrait::kQuadratureNumber);

      const AdjacencyParent left_parent = valid_element ? left_parent_array(element_index) : AdjacencyParent{};
      const AdjacencyParent right_parent = valid_element ? right_parent_array(element_index) : AdjacencyParent{};
      Isize right_quadrature_sequence = 0;
      if (valid_quadrature) {
        const Isize right_rotation =
            AdjacencyElementTrait::kRotationNumber > 1 ? adjacency_right_rotation_array(element_index) : 0;
        right_quadrature_sequence =
            static_cast<Isize>(AdjacencyElementTrait::kRightQuadratureSequence[static_cast<Usize>(right_rotation)]
                                                                              [static_cast<Usize>(quadrature_index)]);
      }

      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> left_quadrature_node_conserved_variable;
      AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolate(
          parent_pack, work_item, shared_buffer, left_quadrature_node_conserved_variable, left_parent, quadrature_index,
          valid_quadrature);

      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> right_quadrature_node_conserved_variable;
      AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolate(
          parent_pack, work_item, shared_buffer, right_quadrature_node_conserved_variable, right_parent,
          right_quadrature_sequence, valid_quadrature);

      if (valid_quadrature) {
        const Isize left_adjacency_accumulate_quadrature_number =
            getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
        const Isize right_adjacency_accumulate_quadrature_number =
            getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(right_parent);
        const Device::VectorView<const Real, SimulationControl::kDimension> normal_vector = normal_vector_array.slice(
            element_index, adjacency_element_number, Device::Slice<SimulationControl::kDimension>::all(),
            Device::Slice<1>::seqN(quadrature_index));
        const Real jacobian_determinant_multiply_weight =
            jacobian_determinant_multiply_weight_array.view(element_index, adjacency_element_number)(quadrature_index);
        const Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
            left_quadrature_node_variable_volume_gradient_adjacency_quadrature =
                parent_pack.getVariableVolumeGradientAdjacencyQuadrature(
                    left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
        const Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
            right_quadrature_node_variable_volume_gradient_adjacency_quadrature =
                parent_pack.getVariableVolumeGradientAdjacencyQuadrature(
                    right_parent, right_adjacency_accumulate_quadrature_number + right_quadrature_sequence);
        GradientFluxDevice<SimulationControl>::computeVariableGradientAdjacencyQuadratureNormalFlux(
            normal_vector, left_quadrature_node_conserved_variable,
            left_quadrature_node_variable_volume_gradient_adjacency_quadrature, jacobian_determinant_multiply_weight);
        GradientFluxDevice<SimulationControl>::computeVariableGradientAdjacencyQuadratureNormalFlux(
            normal_vector, right_quadrature_node_conserved_variable,
            right_quadrature_node_variable_volume_gradient_adjacency_quadrature, -jacobian_determinant_multiply_weight);
        if constexpr (IsNS<SimulationControl::kEquationModel>) {
          const Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
              left_quadrature_node_variable_interface_gradient_adjacency_quadrature =
                  parent_pack.getVariableInterfaceGradientAdjacencyQuadrature(
                      left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
          const Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
              right_quadrature_node_variable_interface_gradient_adjacency_quadrature =
                  parent_pack.getVariableInterfaceGradientAdjacencyQuadrature(
                      right_parent, right_adjacency_accumulate_quadrature_number + right_quadrature_sequence);
          GradientFluxDevice<SimulationControl>::computeVariableInterfaceGradientInteriorAdjacencyQuadratureNormalFlux(
              normal_vector, left_quadrature_node_conserved_variable, right_quadrature_node_conserved_variable,
              left_quadrature_node_variable_interface_gradient_adjacency_quadrature,
              right_quadrature_node_variable_interface_gradient_adjacency_quadrature,
              jacobian_determinant_multiply_weight);
        }
      }
    });
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::
    computeBoundaryAdjacencyElementGradientQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                      SolverDevice<SimulationControl>& solver) {
  if (this->boundary_number_ == 0) {
    return;
  }
  const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  using SharedConserved = Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber,
                                               AdjacencyElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize boundary_number = this->boundary_number_;
  const Isize interior_number = this->interior_number_;
  [[maybe_unused]] const Isize boundary_static_number = this->boundary_static_number_;
  [[maybe_unused]] const Isize boundary_rotate_number = this->boundary_rotate_number_;
  const Isize adjacency_element_number = adjacency_element_mesh.number_;
  const Device::ArrayView<const AdjacencyParent> left_parent_array = adjacency_element_mesh.left_parent_.view();
  [[maybe_unused]] const Device::ArrayView<const BoundaryConditionEnum> boundary_condition_type_array =
      adjacency_element_mesh.boundary_condition_type_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>
      normal_vector_array = adjacency_element_mesh.normal_vector_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kQuadratureNumber>
      jacobian_determinant_multiply_weight_array = adjacency_element_mesh.jacobian_determinant_multiply_weight_.view();
  [[maybe_unused]] const Device::ArrayView<const Real, SimulationControl::kComputationalVariableNumber,
                                           AdjacencyElementTrait::kQuadratureNumber>
      boundary_dummy_right_computational_variable_array = this->boundary_dummy_right_computational_variable_.view();
  const AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl> parent_pack =
      AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl>::make(mesh, solver);
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_buffer{sycl::range<1>{SharedConserved::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(boundary_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, boundary_number};
      const Isize boundary_index = work_item.element_index_;
      const Isize element_index = boundary_index + interior_number;
      const Isize quadrature_index = work_item.local_thread_;
      const bool valid_element = work_item.isValid();
      const bool valid_quadrature = valid_element && (quadrature_index < AdjacencyElementTrait::kQuadratureNumber);
      const AdjacencyParent left_parent = valid_element ? left_parent_array(element_index) : AdjacencyParent{};
      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> left_quadrature_node_conserved_variable;
      AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolate(
          parent_pack, work_item, shared_buffer, left_quadrature_node_conserved_variable, left_parent, quadrature_index,
          valid_quadrature);
      [[maybe_unused]] Device::StaticVector<Real, SimulationControl::kDimension> quadrature_node_rotation_velocity;
      if constexpr (IsNS<SimulationControl::kEquationModel>) {
        const Isize group_end = (static_cast<Isize>(index.get_group_linear_id()) + 1) * WorkGroup::kElementBlock;
        // Keep the condition workgroup-uniform because loadAndInterpolateRotationVelocity calls a group barrier.
        if (boundary_rotate_number > 0 && group_end > boundary_static_number) {
          AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolateRotationVelocity(
              parent_pack, work_item, shared_buffer, quadrature_node_rotation_velocity, left_parent, quadrature_index,
              valid_quadrature);
        } else if (valid_quadrature) {
          quadrature_node_rotation_velocity.setZero();
        }
      }
      if (valid_quadrature) {
        const Isize left_adjacency_accumulate_quadrature_number =
            getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
        const Device::VectorView<const Real, SimulationControl::kDimension> normal_vector = normal_vector_array.slice(
            element_index, adjacency_element_number, Device::Slice<SimulationControl::kDimension>::all(),
            Device::Slice<1>::seqN(quadrature_index));
        const Real jacobian_determinant_multiply_weight =
            jacobian_determinant_multiply_weight_array.view(element_index, adjacency_element_number)(quadrature_index);
        const Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
            left_quadrature_node_variable_volume_gradient_adjacency_quadrature =
                parent_pack.getVariableVolumeGradientAdjacencyQuadrature(
                    left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
        GradientFluxDevice<SimulationControl>::computeVariableGradientAdjacencyQuadratureNormalFlux(
            normal_vector, left_quadrature_node_conserved_variable,
            left_quadrature_node_variable_volume_gradient_adjacency_quadrature, jacobian_determinant_multiply_weight);
        if constexpr (IsNS<SimulationControl::kEquationModel>) {
          const Device::VectorView<const Real, SimulationControl::kComputationalVariableNumber>
              boundary_dummy_right_computational_variable = boundary_dummy_right_computational_variable_array.slice(
                  boundary_index, boundary_number,
                  Device::Slice<SimulationControl::kComputationalVariableNumber>::all(),
                  Device::Slice<1>::seqN(quadrature_index));
          Device::StaticVector<Real, SimulationControl::kComputationalVariableNumber>
              right_quadrature_node_computational_variable;
          for (Isize m = 0; m < SimulationControl::kComputationalVariableNumber; m++) {
            right_quadrature_node_computational_variable(m) = boundary_dummy_right_computational_variable(m);
          }
          const BoundaryConditionEnum boundary_condition_type = boundary_condition_type_array(element_index);
          const Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
              left_quadrature_node_variable_interface_gradient_adjacency_quadrature =
                  parent_pack.getVariableInterfaceGradientAdjacencyQuadrature(
                      left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
          GradientFluxDevice<SimulationControl>::computeVariableInterfaceGradientBoundaryAdjacencyQuadratureNormalFlux(
              normal_vector, quadrature_node_rotation_velocity, left_quadrature_node_conserved_variable,
              right_quadrature_node_computational_variable,
              left_quadrature_node_variable_interface_gradient_adjacency_quadrature, boundary_condition_type,
              jacobian_determinant_multiply_weight);
        }
      }
    });
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::
    computeInterfaceAdjacencyElementGradientQuadrature(const MeshDevice<SimulationControl>& mesh,
                                                       SolverDevice<SimulationControl>& solver) {
  if (this->interface_number_ == 0) {
    return;
  }
  const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  using SharedConserved = Device::SharedMatrix<Real, SimulationControl::kConservedVariableNumber,
                                               AdjacencyElementTrait::kBasisFunctionNumber, WorkGroup::kElementBlock>;
  const Isize total_interface_number = 2 * this->interface_number_;
  const Isize interface_element_offset = this->interior_number_ + this->boundary_number_;
  const Isize adjacency_element_number = adjacency_element_mesh.number_;
  const Device::ArrayView<const AdjacencyParent> left_parent_array = adjacency_element_mesh.left_parent_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>
      normal_vector_array = adjacency_element_mesh.normal_vector_.view();
  const Device::ArrayView<const Real, AdjacencyElementTrait::kQuadratureNumber>
      jacobian_determinant_multiply_weight_array = adjacency_element_mesh.jacobian_determinant_multiply_weight_.view();
  [[maybe_unused]] const Device::ArrayView<const Real, SimulationControl::kConservedVariableNumber,
                                           AdjacencyElementTrait::kQuadratureNumber>
      interface_right_conserved_variable_array = this->interface_right_conserved_variable_.view();
  const AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl> parent_pack =
      AdjacencyFluxParentPackDevice<AdjacencyElementTrait, SimulationControl>::make(mesh, solver);
  queue.submit([&](sycl::handler& cgh) -> void {
    sycl::local_accessor<Real, 1> shared_buffer{sycl::range<1>{SharedConserved::kBufferSize}, cgh};
    cgh.parallel_for(WorkGroup::getNdRange(total_interface_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, total_interface_number};
      const Isize interface_index = work_item.element_index_;
      const Isize element_index = interface_index + interface_element_offset;
      const Isize quadrature_index = work_item.local_thread_;
      const bool valid_element = work_item.isValid();
      const bool valid_quadrature = valid_element && (quadrature_index < AdjacencyElementTrait::kQuadratureNumber);

      const AdjacencyParent left_parent = valid_element ? left_parent_array(element_index) : AdjacencyParent{};

      Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> left_quadrature_node_conserved_variable;
      AdjacencyElementVariableDevice<AdjacencyElementTrait, SimulationControl>::loadAndInterpolate(
          parent_pack, work_item, shared_buffer, left_quadrature_node_conserved_variable, left_parent, quadrature_index,
          valid_quadrature);

      if (valid_quadrature) {
        const Isize left_adjacency_accumulate_quadrature_number =
            getAdjacencyElementAccumulateQuadratureNumber<AdjacencyElementTrait, SimulationControl>(left_parent);
        const Device::VectorView<const Real, SimulationControl::kDimension> normal_vector = normal_vector_array.slice(
            element_index, adjacency_element_number, Device::Slice<SimulationControl::kDimension>::all(),
            Device::Slice<1>::seqN(quadrature_index));
        const Real jacobian_determinant_multiply_weight =
            jacobian_determinant_multiply_weight_array.view(element_index, adjacency_element_number)(quadrature_index);
        const Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
            left_quadrature_node_variable_volume_gradient_adjacency_quadrature =
                parent_pack.getVariableVolumeGradientAdjacencyQuadrature(
                    left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
        GradientFluxDevice<SimulationControl>::computeVariableGradientAdjacencyQuadratureNormalFlux(
            normal_vector, left_quadrature_node_conserved_variable,
            left_quadrature_node_variable_volume_gradient_adjacency_quadrature, jacobian_determinant_multiply_weight);
        if constexpr (IsNS<SimulationControl::kEquationModel>) {
          const Device::VectorView<const Real, SimulationControl::kConservedVariableNumber>
              interface_right_conserved_variable = interface_right_conserved_variable_array.slice(
                  interface_index, total_interface_number,
                  Device::Slice<SimulationControl::kConservedVariableNumber>::all(),
                  Device::Slice<1>::seqN(quadrature_index));
          Device::StaticVector<Real, SimulationControl::kConservedVariableNumber>
              right_quadrature_node_conserved_variable;
          for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
            right_quadrature_node_conserved_variable(m) = interface_right_conserved_variable(m);
          }
          const Device::VectorView<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>
              left_quadrature_node_variable_interface_gradient_adjacency_quadrature =
                  parent_pack.getVariableInterfaceGradientAdjacencyQuadrature(
                      left_parent, left_adjacency_accumulate_quadrature_number + quadrature_index);
          GradientFluxDevice<SimulationControl>::computeVariableInterfaceGradientInteriorAdjacencyQuadratureNormalFlux(
              normal_vector, left_quadrature_node_conserved_variable, right_quadrature_node_conserved_variable,
              left_quadrature_node_variable_interface_gradient_adjacency_quadrature,
              left_quadrature_node_variable_interface_gradient_adjacency_quadrature,
              jacobian_determinant_multiply_weight);
        }
      }
    });
  });
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::computeAdjacencyGradientQuadrature(
    const MeshDevice<SimulationControl>& mesh) {
  forEachAdjacencyElementType<SimulationControl>([&]<typename AdjacencyElementTrait>() -> void {
    AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>& adjacency_element_solver =
        this->*getAdjacencyElement<AdjacencyElementTrait>();
    adjacency_element_solver.computeInteriorAdjacencyElementGradientQuadrature(mesh, *this);
    adjacency_element_solver.computeBoundaryAdjacencyElementGradientQuadrature(mesh, *this);
    if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line ||
                  AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
      adjacency_element_solver.computeInterfaceAdjacencyElementGradientQuadrature(mesh, *this);
    }
  });
}

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_SPATIAL_DISCRETE_CPP_
