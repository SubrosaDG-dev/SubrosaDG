/**
 * @file RotatingInterface.cpp
 * @brief The header file of rotating interface.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2026-05-29
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_ROTATING_INTERFACE_CPP_
#define SUBROSA_DG_ROTATING_INTERFACE_CPP_

#include <oneapi/tbb.h>

#include <Eigen/Core>
#include <sycl/sycl.hpp>

#include "Mesh/ReadControl.cpp"
#include "Solver/SolveControl.cpp"

namespace SubrosaDG {

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolver<VolumeElementTrait, SimulationControl>::rotateVolumeElementMesh(
    VolumeElementMesh<VolumeElementTrait>& volume_element_mesh,
    const Eigen::Vector<Real, SimulationControl::kDimension>& rotation_center,
    [[maybe_unused]] const Eigen::Vector<Real, 3>& rotation_axis, const Real rotation_angular_velocity,
    const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& rotation_matrix) {
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, this->rotate_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = i + this->static_number_;
          for (Isize j = 0; j < VolumeElementTrait::kAllNodeNumber; j++) {
            volume_element_mesh.node_coordinate_(element_index).col(j) =
                rotation_center +
                rotation_matrix *
                    (volume_element_mesh.node_coordinate_initial_(element_index).col(j) - rotation_center);
            if constexpr (SimulationControl::kDimension == 2) {
              this->variable_rotation_velocity_coefficient_(element_index)(0, j) =
                  -rotation_angular_velocity *
                  (volume_element_mesh.node_coordinate_(element_index)(1, j) - rotation_center(1));
              this->variable_rotation_velocity_coefficient_(element_index)(1, j) =
                  rotation_angular_velocity *
                  (volume_element_mesh.node_coordinate_(element_index)(0, j) - rotation_center(0));
            } else if constexpr (SimulationControl::kDimension == 3) {
              this->variable_rotation_velocity_coefficient_(element_index).col(j) =
                  rotation_angular_velocity *
                  rotation_axis.cross(volume_element_mesh.node_coordinate_(element_index).col(j) - rotation_center);
            }
          }
        }
      });
}

template <typename VolumeElementTrait, typename SimulationControl>
inline void VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>::rotateVolumeElementMesh(
    VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh,
    const Device::Vector<Real, SimulationControl::kDimension>& rotation_center,
    [[maybe_unused]] const Device::Vector<Real, 3>& rotation_axis, const Real rotation_angular_velocity,
    const Device::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& rotation_matrix) {
  queue.submit([&](sycl::handler& cgh) -> void {
    cgh.parallel_for(getNdRange(this->rotate_number_), [=, this](sycl::nd_item<1> index) -> void {
      const auto i = static_cast<Isize>(index.get_global_id(0));
      if (i >= this->rotate_number_) {
        return;
      }
      const Isize element_index = i + this->static_number_;
      auto& volume_element_mesh_mutable = const_cast<VolumeElementMeshDevice<VolumeElementTrait>&>(volume_element_mesh);
      const Device::View<const Device::Matrix<Real, VolumeElementTrait::kDimension, VolumeElementTrait::kAllNodeNumber>>
          node_coordinate_initial = volume_element_mesh.node_coordinate_initial_.view(element_index, this->number_);
      Device::View<Device::Matrix<Real, VolumeElementTrait::kDimension, VolumeElementTrait::kAllNodeNumber>>
          node_coordinate = volume_element_mesh_mutable.node_coordinate_.view(element_index, this->number_);
      Device::View<Device::Matrix<Real, SimulationControl::kDimension, VolumeElementTrait::kAllNodeNumber>>
          variable_rotation_velocity_coefficient =
              this->variable_rotation_velocity_coefficient_.view(element_index, this->number_);
      for (Isize j = 0; j < VolumeElementTrait::kAllNodeNumber; j++) {
        for (Isize m = 0; m < SimulationControl::kDimension; m++) {
          Real sum = 0.0_r;
          for (Isize n = 0; n < SimulationControl::kDimension; n++) {
            sum += rotation_matrix(m, n) * (node_coordinate_initial(n, j) - rotation_center(n));
          }
          node_coordinate(m, j) = rotation_center(m) + sum;
        }
        if constexpr (SimulationControl::kDimension == 2) {
          variable_rotation_velocity_coefficient(0, j) =
              -rotation_angular_velocity * (node_coordinate(1, j) - rotation_center(1));
          variable_rotation_velocity_coefficient(1, j) =
              rotation_angular_velocity * (node_coordinate(0, j) - rotation_center(0));
        } else if constexpr (SimulationControl::kDimension == 3) {
          variable_rotation_velocity_coefficient(0, j) =
              rotation_angular_velocity * (rotation_axis(1) * (node_coordinate(2, j) - rotation_center(2)) -
                                           rotation_axis(2) * (node_coordinate(1, j) - rotation_center(1)));
          variable_rotation_velocity_coefficient(1, j) =
              rotation_angular_velocity * (rotation_axis(2) * (node_coordinate(0, j) - rotation_center(0)) -
                                           rotation_axis(0) * (node_coordinate(2, j) - rotation_center(2)));
          variable_rotation_velocity_coefficient(2, j) =
              rotation_angular_velocity * (rotation_axis(0) * (node_coordinate(1, j) - rotation_center(1)) -
                                           rotation_axis(1) * (node_coordinate(0, j) - rotation_center(0)));
        }
      }
    });
  });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::rotateAdjacencyElementMesh(
    AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh,
    const Eigen::Vector<Real, SimulationControl::kDimension>& rotation_center,
    const Eigen::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& rotation_matrix) {
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, this->rotate_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          Isize element_index;
          if (i < this->interior_rotate_number_) {
            element_index = i + this->interior_static_number_;
          } else if (i < this->interior_rotate_number_ + this->boundary_rotate_number_) {
            element_index = i + this->interior_static_number_ + this->boundary_static_number_;
          } else {
            element_index = i + this->interior_static_number_ + this->boundary_static_number_ + this->interface_number_;
          }
          for (Isize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
            adjacency_element_mesh.node_coordinate_(element_index).col(j) =
                rotation_center +
                rotation_matrix *
                    (adjacency_element_mesh.node_coordinate_initial_(element_index).col(j) - rotation_center);
          }
        }
      });
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::rotateAdjacencyElementMesh(
    AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh,
    const Device::Vector<Real, SimulationControl::kDimension>& rotation_center,
    const Device::Matrix<Real, SimulationControl::kDimension, SimulationControl::kDimension>& rotation_matrix) {
  queue.submit([&](sycl::handler& cgh) -> void {
    cgh.parallel_for(getNdRange(this->rotate_number_), [=, this](sycl::nd_item<1> index) -> void {
      const auto i = static_cast<Isize>(index.get_global_id(0));
      if (i >= this->rotate_number_) {
        return;
      }
      Isize element_index;
      if (i < this->interior_rotate_number_) {
        element_index = i + this->interior_static_number_;
      } else if (i < this->interior_rotate_number_ + this->boundary_rotate_number_) {
        element_index = i + this->interior_static_number_ + this->boundary_static_number_;
      } else {
        element_index = i + this->interior_static_number_ + this->boundary_static_number_ + this->interface_number_;
      }
      auto& adjacency_element_mesh_mutable =
          const_cast<AdjacencyElementMeshDevice<AdjacencyElementTrait>&>(adjacency_element_mesh);
      const Device::View<
          const Device::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kAllNodeNumber>>
          node_coordinate_initial = adjacency_element_mesh.node_coordinate_initial_.view(element_index, this->number_);
      Device::View<Device::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kAllNodeNumber>>
          node_coordinate = adjacency_element_mesh_mutable.node_coordinate_.view(element_index, this->number_);
      for (Isize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
        for (Isize m = 0; m < SimulationControl::kDimension; m++) {
          Real sum = 0.0_r;
          for (Isize n = 0; n < SimulationControl::kDimension; n++) {
            sum += rotation_matrix(m, n) * (node_coordinate_initial(n, j) - rotation_center(n));
          }
          node_coordinate(m, j) = rotation_center(m) + sum;
        }
      }
    });
  });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::rotateMesh(Mesh<SimulationControl>& mesh, const Real time) {
  const Real angle = time * this->rotation_angular_velocity_;
  if constexpr (SimulationControl::kDimension == 2) {
    Transformation::Rotation::getMatrix(angle, this->rotation_matrix_);
  } else if constexpr (SimulationControl::kDimension == 3) {
    Transformation::AngleAxis::getMatrix(this->rotation_axis_, angle, this->rotation_matrix_);
  }
  if constexpr (SimulationControl::kDimension >= 2) {
    forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
      VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
          this->*getVolumeElement<VolumeElementTrait>();
      VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
          mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
      volume_element_solver.rotateVolumeElementMesh(volume_element_mesh, this->rotation_center_, this->rotation_axis_,
                                                    this->rotation_angular_velocity_, this->rotation_matrix_);
      volume_element_mesh.computeVolumeElementJacobian(false);
    });
    forEachAdjacencyElementType<SimulationControl>([&]<typename AdjacencyElementTrait>() -> void {
      AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>& adjacency_element_solver =
          this->*getAdjacencyElement<AdjacencyElementTrait>();
      AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
          mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
      adjacency_element_solver.rotateAdjacencyElementMesh(adjacency_element_mesh, this->rotation_center_,
                                                          this->rotation_matrix_);
      adjacency_element_mesh.computeAdjacencyElementQuadratureNodeCoordinate(false);
      adjacency_element_mesh.computeAdjacencyElementNormalVector(false);
    });
  }
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::rotateMesh(MeshDevice<SimulationControl>& mesh, const Real time) {
  queue
      .submit([&](sycl::handler& cgh) -> void {
        cgh.parallel_for(getNdRange(1), [=, this](sycl::nd_item<1> index) -> void {
          const auto i = static_cast<Isize>(index.get_global_id(0));
          if (i >= 1) {
            return;
          }
          const Real angle = time * this->rotation_angular_velocity_;
          if constexpr (SimulationControl::kDimension == 2) {
            Transformation::RotationDevice::getMatrix(angle, this->rotation_matrix_);
          } else if constexpr (SimulationControl::kDimension == 3) {
            Transformation::AngleAxisDevice::getMatrix(this->rotation_axis_, angle, this->rotation_matrix_);
          }
        });
      })
      .wait();
  if constexpr (SimulationControl::kDimension >= 2) {
    forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
      VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
          this->*getVolumeElement<VolumeElementTrait>();
      VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
          mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
      volume_element_solver.rotateVolumeElementMesh(volume_element_mesh, this->rotation_center_, this->rotation_axis_,
                                                    this->rotation_angular_velocity_, this->rotation_matrix_);
    });
    forEachAdjacencyElementType<SimulationControl>([&]<typename AdjacencyElementTrait>() -> void {
      AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>& adjacency_element_solver =
          this->*getAdjacencyElement<AdjacencyElementTrait>();
      AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
          mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
      adjacency_element_solver.rotateAdjacencyElementMesh(adjacency_element_mesh, this->rotation_center_,
                                                          this->rotation_matrix_);
    });
  }
  queue.wait();
  if constexpr (SimulationControl::kDimension >= 2) {
    forEachVolumeElementType<SimulationControl>([&]<typename VolumeElementTrait>() -> void {
      VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
          mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
      volume_element_mesh.computeVolumeElementJacobian(false);
    });
    forEachAdjacencyElementType<SimulationControl>([&]<typename AdjacencyElementTrait>() -> void {
      AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
          mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
      adjacency_element_mesh.computeAdjacencyElementQuadratureNodeCoordinate(false);
      adjacency_element_mesh.computeAdjacencyElementNormalVector(false);
    });
  }
  queue.wait();
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::updateAdjacencyElementInterfaceVariable(
    Mesh<SimulationControl>& mesh, const Solver<SimulationControl>& solver) {
  AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, 2 * this->interface_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = i + this->interior_number_ + this->boundary_number_;
          Eigen::Vector<Real, AdjacencyElementTrait::kDimension + 1> adjacency_quadrature_node_coordinate;
          Eigen::Vector<Real, AdjacencyElementTrait::kDimension> adjacency_local_coordinate;
          Eigen::Vector<Real, AdjacencyElementTrait::kBasisFunctionNumber> interface_basis_function;
          for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
            adjacency_quadrature_node_coordinate =
                adjacency_element_mesh.quadrature_node_coordinate_(element_index).col(j);
            const Isize interface_opposite_element_index =
                adjacency_element_mesh.getAdjacencyOppositeElementIndexFromGlobalCoordinate(
                    solver.rotation_center_, solver.rotation_matrix_, adjacency_quadrature_node_coordinate, i);
            adjacency_element_mesh.interface_opposite_element_index_(i)(j) = interface_opposite_element_index;
            const AdjacencyParent& interface_parent =
                adjacency_element_mesh.left_parent_(interface_opposite_element_index);
            adjacency_element_mesh.computeAdjacencyElementLocalCoordinateFromGlobalCoordinate(
                adjacency_quadrature_node_coordinate, adjacency_local_coordinate, interface_opposite_element_index);
            adjacency_element_mesh.computeLagrangeValue(adjacency_local_coordinate, interface_basis_function);
            adjacency_element_mesh.interface_basis_function_(i).col(j) = interface_basis_function;
            dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
                interface_parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
                  const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
                      solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
                  const Isize node_offset = VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(
                      interface_parent.adjacency_sequence_)];
                  const Eigen::Map<const Eigen::Vector<Isize, AdjacencyElementTrait::kBasisFunctionNumber>> node_index(
                      VolumeElementTrait::kPerAdjacencyNodeIndex.data() + node_offset);
                  this->interface_right_conserved_variable_(i).col(j) =
                      volume_element_solver.variable_basis_function_coefficient_(interface_parent.index_)(
                          Eigen::placeholders::all, node_index) *
                      interface_basis_function;
                });
          }
        }
      });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::updateInterfaceVariable(Mesh<SimulationControl>& mesh) {
  if constexpr (HasAdjacencyLine<SimulationControl::kMeshModel>) {
    this->line_.updateAdjacencyElementInterfaceVariable(mesh, *this);
  } else if constexpr (HasAdjacencyQuadrangle<SimulationControl::kMeshModel>) {
    this->quadrangle_.updateAdjacencyElementInterfaceVariable(mesh, *this);
  }
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolver<AdjacencyElementTrait, SimulationControl>::updateAdjacencyElementInterfaceVariableGradient(
    const Mesh<SimulationControl>& mesh, const Solver<SimulationControl>& solver) {
  const AdjacencyElementMesh<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*Mesh<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, 2 * this->interface_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
            const Isize interface_opposite_element_index =
                adjacency_element_mesh.interface_opposite_element_index_(i)(j);
            const AdjacencyParent& interface_parent =
                adjacency_element_mesh.left_parent_(interface_opposite_element_index);
            dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
                interface_parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
                  const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
                      solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
                  const Isize node_offset = VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(
                      interface_parent.adjacency_sequence_)];
                  const Eigen::Map<const Eigen::Vector<Isize, AdjacencyElementTrait::kBasisFunctionNumber>> node_index(
                      VolumeElementTrait::kPerAdjacencyNodeIndex.data() + node_offset);
                  if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
                    this->interface_right_conserved_variable_gradient_(i).col(j) =
                        volume_element_solver.variable_gradient_basis_function_coefficient_(interface_parent.index_)(
                            Eigen::placeholders::all, node_index) *
                        adjacency_element_mesh.interface_basis_function_(i).col(j);
                  } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
                    this->interface_right_conserved_variable_gradient_(i).col(j) =
                        (volume_element_solver.variable_volume_gradient_basis_function_coefficient_(
                             interface_parent.index_)(Eigen::placeholders::all, node_index) +
                         volume_element_solver.variable_interface_gradient_basis_function_coefficient_(
                             interface_parent.index_)(
                             Eigen::placeholders::all,
                             Eigen::seqN(node_offset, Eigen::fix<AdjacencyElementTrait::kBasisFunctionNumber>))) *
                        adjacency_element_mesh.interface_basis_function_(i).col(j);
                  }
                });
          }
        }
      });
}

template <typename SimulationControl>
inline void Solver<SimulationControl>::updateInterfaceVariableGradient(const Mesh<SimulationControl>& mesh) {
  if constexpr (HasAdjacencyLine<SimulationControl::kMeshModel>) {
    this->line_.updateAdjacencyElementInterfaceVariableGradient(mesh, *this);
  } else if constexpr (HasAdjacencyQuadrangle<SimulationControl::kMeshModel>) {
    this->quadrangle_.updateAdjacencyElementInterfaceVariableGradient(mesh, *this);
  }
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::updateAdjacencyElementInterfaceVariable(
    MeshDevice<SimulationControl>& mesh, const SolverDevice<SimulationControl>& solver) {
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  const Isize total_interface_number = 2 * this->interface_number_;
  queue.submit([&](sycl::handler& cgh) -> void {
    cgh.parallel_for(WorkGroup::getNdRange(total_interface_number), [=, this](sycl::nd_item<1> item) -> void {
      const typename WorkGroup::WorkItem work_item{item, total_interface_number};
      const Isize j = work_item.local_thread_;
      if (!work_item.isValid() || j >= AdjacencyElementTrait::kQuadratureNumber) {
        return;
      }
      const Isize i = work_item.element_index_;
      const Isize element_index = i + this->interior_number_ + this->boundary_number_;
      const Device::View<
          const Device::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>>
          quadrature_node_coordinate =
              adjacency_element_mesh.quadrature_node_coordinate_.view(element_index, this->number_);
      Device::StaticVector<Real, AdjacencyElementTrait::kDimension + 1> adjacency_quadrature_node_coordinate;
      for (Isize m = 0; m < AdjacencyElementTrait::kDimension + 1; m++) {
        adjacency_quadrature_node_coordinate(m) = quadrature_node_coordinate(m, j);
      }
      const Isize interface_element_index = adjacency_element_mesh.getAdjacencyOppositeElementIndexFromGlobalCoordinate(
          solver.rotation_center_, solver.rotation_matrix_, adjacency_quadrature_node_coordinate, i);
      Device::View<Device::Vector<Isize, AdjacencyElementTrait::kQuadratureNumber>> interface_opposite_element_index =
          const_cast<AdjacencyElementMeshDevice<AdjacencyElementTrait>&>(adjacency_element_mesh)
              .interface_opposite_element_index_.view(i, total_interface_number);
      interface_opposite_element_index(j) = interface_element_index;
      const AdjacencyParent& interface_parent = adjacency_element_mesh.left_parent_(interface_element_index);
      Device::StaticVector<Real, AdjacencyElementTrait::kDimension> adjacency_local_coordinate;
      adjacency_element_mesh.computeAdjacencyElementLocalCoordinateFromGlobalCoordinate(
          adjacency_quadrature_node_coordinate, adjacency_local_coordinate, interface_element_index);
      Device::StaticVector<Real, AdjacencyElementTrait::kBasisFunctionNumber> interface_basis_function;
      adjacency_element_mesh.computeLagrangeValue(adjacency_local_coordinate, interface_basis_function);
      Device::View<
          Device::Matrix<Real, AdjacencyElementTrait::kBasisFunctionNumber, AdjacencyElementTrait::kQuadratureNumber>>
          cached_interface_basis_function =
              const_cast<AdjacencyElementMeshDevice<AdjacencyElementTrait>&>(adjacency_element_mesh)
                  .interface_basis_function_.view(i, total_interface_number);
      for (Isize a = 0; a < AdjacencyElementTrait::kBasisFunctionNumber; a++) {
        cached_interface_basis_function(a, j) = interface_basis_function(a);
      }
      dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
          interface_parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
            const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
                solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
            const Isize node_offset =
                VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(interface_parent.adjacency_sequence_)];
            const Device::View<const Device::Matrix<Real, SimulationControl::kConservedVariableNumber,
                                                    VolumeElementTrait::kBasisFunctionNumber>>
                variable_basis_function_coefficient = volume_element_solver.variable_basis_function_coefficient_.view(
                    interface_parent.index_, volume_element_solver.number_);
            Device::View<Device::Vector<Real, SimulationControl::kConservedVariableNumber>>
                interface_conserved_variable = this->interface_right_conserved_variable_.slice(
                    i, total_interface_number, Device::Slice<SimulationControl::kConservedVariableNumber>::all(),
                    Device::Slice<1>::seqN(j));
            Device::StaticVector<Real, SimulationControl::kConservedVariableNumber> conserved_sum;
            conserved_sum.setZero();
            for (Isize a = 0; a < AdjacencyElementTrait::kBasisFunctionNumber; a++) {
              const Real basis_value = interface_basis_function(a);
              const Isize n = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_offset + a)];
#pragma unroll
              for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
                conserved_sum(m) += variable_basis_function_coefficient(m, n) * basis_value;
              }
            }
#pragma unroll
            for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
              interface_conserved_variable(m) = conserved_sum(m);
            }
          });
    });
  });
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::updateInterfaceVariable(MeshDevice<SimulationControl>& mesh) {
  if constexpr (HasAdjacencyLine<SimulationControl::kMeshModel>) {
    this->line_.updateAdjacencyElementInterfaceVariable(mesh, *this);
  } else if constexpr (HasAdjacencyQuadrangle<SimulationControl::kMeshModel>) {
    this->quadrangle_.updateAdjacencyElementInterfaceVariable(mesh, *this);
  }
  queue.wait();
}

template <typename AdjacencyElementTrait, typename SimulationControl>
inline void
AdjacencyElementSolverDevice<AdjacencyElementTrait, SimulationControl>::updateAdjacencyElementInterfaceVariableGradient(
    const MeshDevice<SimulationControl>& mesh, const SolverDevice<SimulationControl>& solver) {
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  const Isize total_interface_number = 2 * this->interface_number_;
  queue.submit([&](sycl::handler& cgh) -> void {
    cgh.parallel_for(WorkGroup::getNdRange(total_interface_number), [=, this](sycl::nd_item<1> item) -> void {
      const typename WorkGroup::WorkItem work_item{item, total_interface_number};
      const Isize j = work_item.local_thread_;
      if (!work_item.isValid() || j >= AdjacencyElementTrait::kQuadratureNumber) {
        return;
      }
      const Isize i = work_item.element_index_;
      const Device::View<const Device::Vector<Isize, AdjacencyElementTrait::kQuadratureNumber>>
          interface_opposite_element_index =
              adjacency_element_mesh.interface_opposite_element_index_.view(i, total_interface_number);
      const Device::View<const Device::Matrix<Real, AdjacencyElementTrait::kBasisFunctionNumber,
                                              AdjacencyElementTrait::kQuadratureNumber>>
          interface_basis_function = adjacency_element_mesh.interface_basis_function_.view(i, total_interface_number);
      const Isize interface_element_index = interface_opposite_element_index(j);
      const AdjacencyParent& interface_parent = adjacency_element_mesh.left_parent_(interface_element_index);
      Device::View<Device::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
          interface_conserved_variable_gradient = this->interface_right_conserved_variable_gradient_.slice(
              i, total_interface_number,
              Device::Slice<SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>::all(),
              Device::Slice<1>::seqN(j));
      dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
          interface_parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
            const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
                solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
            const Isize node_offset =
                VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(interface_parent.adjacency_sequence_)];
            constexpr Isize kGradientComponentNumber =
                SimulationControl::kConservedVariableNumber * SimulationControl::kDimension;
            Device::StaticVector<Real, kGradientComponentNumber> gradient_sum;
            gradient_sum.setZero();
            if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
              const Device::View<
                  const Device::Matrix<Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>>
                  variable_gradient_basis_function_coefficient =
                      volume_element_solver.variable_gradient_basis_function_coefficient_.view(
                          interface_parent.index_, volume_element_solver.number_);
              for (Isize a = 0; a < AdjacencyElementTrait::kBasisFunctionNumber; a++) {
                const Real basis_value = interface_basis_function(a, j);
                const Isize n = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_offset + a)];
#pragma unroll
                for (Isize m = 0; m < kGradientComponentNumber; m++) {
                  gradient_sum(m) += variable_gradient_basis_function_coefficient(m, n) * basis_value;
                }
              }
            } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
              const Device::View<
                  const Device::Matrix<Real, kGradientComponentNumber, VolumeElementTrait::kBasisFunctionNumber>>
                  variable_volume_gradient_basis_function_coefficient =
                      volume_element_solver.variable_volume_gradient_basis_function_coefficient_.view(
                          interface_parent.index_, volume_element_solver.number_);
              const Device::View<
                  const Device::Matrix<Real, kGradientComponentNumber, VolumeElementTrait::kAllAdjacencyNodeNumber>>
                  variable_interface_gradient_basis_function_coefficient =
                      volume_element_solver.variable_interface_gradient_basis_function_coefficient_.view(
                          interface_parent.index_, volume_element_solver.number_);
              for (Isize a = 0; a < AdjacencyElementTrait::kBasisFunctionNumber; a++) {
                const Real basis_value = interface_basis_function(a, j);
                const Isize n = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_offset + a)];
#pragma unroll
                for (Isize m = 0; m < kGradientComponentNumber; m++) {
                  gradient_sum(m) += (variable_volume_gradient_basis_function_coefficient(m, n) +
                                      variable_interface_gradient_basis_function_coefficient(m, node_offset + a)) *
                                     basis_value;
                }
              }
            }
#pragma unroll
            for (Isize m = 0; m < kGradientComponentNumber; m++) {
              interface_conserved_variable_gradient(m) = gradient_sum(m);
            }
          });
    });
  });
}

template <typename SimulationControl>
inline void SolverDevice<SimulationControl>::updateInterfaceVariableGradient(
    const MeshDevice<SimulationControl>& mesh) {
  if constexpr (HasAdjacencyLine<SimulationControl::kMeshModel>) {
    this->line_.updateAdjacencyElementInterfaceVariableGradient(mesh, *this);
  } else if constexpr (HasAdjacencyQuadrangle<SimulationControl::kMeshModel>) {
    this->quadrangle_.updateAdjacencyElementInterfaceVariableGradient(mesh, *this);
  }
  queue.wait();
}

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_ROTATING_INTERFACE_CPP_
