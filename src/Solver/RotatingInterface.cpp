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
            dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
                interface_parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
                  const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
                      mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
                  const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
                      solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
                  Eigen::Vector<Real, VolumeElementTrait::kDimension> volume_local_coordinate;
                  adjacency_element_mesh.template getAdjacencyElementParentVolumeLocalCoordinate<VolumeElementTrait>(
                      volume_element_mesh.lagrange_basic_node_coordinate_, adjacency_local_coordinate,
                      volume_local_coordinate, interface_parent.adjacency_sequence_);
                  adjacency_element_mesh.interface_volume_local_coordinate_(i).col(j) = volume_local_coordinate;
                  Eigen::Vector<Real, VolumeElementTrait::kAllBasisFunctionNumber> interface_volume_basis_function;
                  volume_element_mesh.computeLagrangeValue(volume_local_coordinate, interface_volume_basis_function);
                  this->interface_right_conserved_variable_(i).col(j) =
                      volume_element_solver.variable_basis_function_coefficient_(interface_parent.index_) *
                      interface_volume_basis_function;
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
                  const VolumeElementMesh<VolumeElementTrait>& volume_element_mesh =
                      mesh.*Mesh<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
                  const VolumeElementSolver<VolumeElementTrait, SimulationControl>& volume_element_solver =
                      solver.*Solver<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
                  const Eigen::Vector<Real, VolumeElementTrait::kDimension> volume_local_coordinate =
                      adjacency_element_mesh.interface_volume_local_coordinate_(i).col(j);
                  Eigen::Vector<Real, VolumeElementTrait::kAllBasisFunctionNumber> interface_volume_basis_function;
                  volume_element_mesh.computeLagrangeValue(volume_local_coordinate, interface_volume_basis_function);
                  if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
                    this->interface_right_conserved_variable_gradient_(i).col(j) =
                        volume_element_solver.variable_gradient_basis_function_coefficient_(interface_parent.index_) *
                        interface_volume_basis_function;
                  } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
                    const Isize node_offset = VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(
                        interface_parent.adjacency_sequence_)];
                    const Eigen::Map<const Eigen::Vector<Isize, AdjacencyElementTrait::kAllBasisFunctionNumber>>
                        node_index(VolumeElementTrait::kPerAdjacencyNodeIndex.data() + node_offset);
                    this->interface_right_conserved_variable_gradient_(i).col(j) =
                        (volume_element_solver.variable_volume_gradient_basis_function_coefficient_(
                             interface_parent.index_)(Eigen::placeholders::all, node_index) +
                         volume_element_solver.variable_interface_gradient_basis_function_coefficient_(
                             interface_parent.index_)(
                             Eigen::placeholders::all,
                             Eigen::seqN(node_offset, Eigen::fix<AdjacencyElementTrait::kAllBasisFunctionNumber>))) *
                        interface_volume_basis_function(node_index);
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
  AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  queue.submit([&](sycl::handler& cgh) -> void {
    cgh.parallel_for(getNdRange(2 * this->interface_number_), [=, this](sycl::nd_item<1> index) -> void {
      const auto i = static_cast<Isize>(index.get_global_id(0));
      if (i >= 2 * this->interface_number_) {
        return;
      }
      const Isize element_index = i + this->interior_number_ + this->boundary_number_;
      Device::StaticVector<Real, AdjacencyElementTrait::kDimension + 1> adjacency_quadrature_node_coordinate;
      Device::StaticVector<Real, AdjacencyElementTrait::kDimension> adjacency_local_coordinate;
      const Device::View<
          const Device::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>>
          quadrature_node_coordinate =
              adjacency_element_mesh.quadrature_node_coordinate_.view(element_index, this->number_);
      Device::View<Device::Vector<Isize, AdjacencyElementTrait::kQuadratureNumber>> interface_opposite_element_index =
          const_cast<AdjacencyElementMeshDevice<AdjacencyElementTrait>&>(adjacency_element_mesh)
              .interface_opposite_element_index_.view(i, 2 * this->interface_number_);
      Device::View<
          Device::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>>
          interface_volume_local_coordinate =
              const_cast<AdjacencyElementMeshDevice<AdjacencyElementTrait>&>(adjacency_element_mesh)
                  .interface_volume_local_coordinate_.view(i, 2 * this->interface_number_);
      for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
        for (Isize m = 0; m < AdjacencyElementTrait::kDimension + 1; m++) {
          adjacency_quadrature_node_coordinate(m) = quadrature_node_coordinate(m, j);
        }
        const Isize interface_element_index =
            adjacency_element_mesh.getAdjacencyOppositeElementIndexFromGlobalCoordinate(
                solver.rotation_center_, solver.rotation_matrix_, adjacency_quadrature_node_coordinate, i);
        interface_opposite_element_index(j) = interface_element_index;
        const AdjacencyParent& interface_parent = adjacency_element_mesh.left_parent_(interface_element_index);
        adjacency_element_mesh.computeAdjacencyElementLocalCoordinateFromGlobalCoordinate(
            adjacency_quadrature_node_coordinate, adjacency_local_coordinate, interface_element_index);
        dispatchAdjacencyParentVolumeElement<AdjacencyElementTrait, SimulationControl>(
            interface_parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
              const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
                  mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
              const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
                  solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
              Device::StaticVector<Real, VolumeElementTrait::kDimension> volume_local_coordinate;
              adjacency_element_mesh.template getAdjacencyElementParentVolumeLocalCoordinate<VolumeElementTrait>(
                  volume_element_mesh.lagrange_basic_node_coordinate_, adjacency_local_coordinate,
                  volume_local_coordinate, interface_parent.adjacency_sequence_);
              for (Isize m = 0; m < VolumeElementTrait::kDimension; m++) {
                interface_volume_local_coordinate(m, j) = volume_local_coordinate(m);
              }
              Device::StaticVector<Real, VolumeElementTrait::kAllBasisFunctionNumber> interface_volume_basis_function;
              volume_element_mesh.computeLagrangeValue(volume_local_coordinate, interface_volume_basis_function);
              const Device::View<const Device::Matrix<Real, SimulationControl::kConservedVariableNumber,
                                                      VolumeElementTrait::kAllBasisFunctionNumber>>
                  variable_basis_function_coefficient = volume_element_solver.variable_basis_function_coefficient_.view(
                      interface_parent.index_, volume_element_solver.number_);
              Device::View<Device::Vector<Real, SimulationControl::kConservedVariableNumber>>
                  interface_conserved_variable = this->interface_right_conserved_variable_.slice(
                      i, 2 * this->interface_number_, Device::Slice<SimulationControl::kConservedVariableNumber>::all(),
                      Device::Slice<1>::seqN(j));
              for (Isize m = 0; m < SimulationControl::kConservedVariableNumber; m++) {
                Real sum = 0.0_r;
                for (Isize n = 0; n < VolumeElementTrait::kAllBasisFunctionNumber; n++) {
                  sum += variable_basis_function_coefficient(m, n) * interface_volume_basis_function(n);
                }
                interface_conserved_variable(m) = sum;
              }
            });
      }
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
  const AdjacencyElementMeshDevice<AdjacencyElementTrait>& adjacency_element_mesh =
      mesh.*MeshDevice<SimulationControl>::template getAdjacencyElement<AdjacencyElementTrait>();
  queue.submit([&](sycl::handler& cgh) -> void {
    cgh.parallel_for(getNdRange(2 * this->interface_number_), [=, this](sycl::nd_item<1> index) -> void {
      const auto i = static_cast<Isize>(index.get_global_id(0));
      if (i >= 2 * this->interface_number_) {
        return;
      }
      const Device::View<const Device::Vector<Isize, AdjacencyElementTrait::kQuadratureNumber>>
          interface_opposite_element_index =
              adjacency_element_mesh.interface_opposite_element_index_.view(i, 2 * this->interface_number_);
      const Device::View<
          const Device::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kQuadratureNumber>>
          interface_volume_local_coordinate =
              adjacency_element_mesh.interface_volume_local_coordinate_.view(i, 2 * this->interface_number_);
      for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
        const Isize interface_element_index = interface_opposite_element_index(j);
        const AdjacencyParent& interface_parent = adjacency_element_mesh.left_parent_(interface_element_index);
        dispatchAdjacencyParentVolumeElement<
            AdjacencyElementTrait,
            SimulationControl>(interface_parent.gmsh_type_, [&]<typename VolumeElementTrait>() -> void {
          const VolumeElementMeshDevice<VolumeElementTrait>& volume_element_mesh =
              mesh.*MeshDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
          const VolumeElementSolverDevice<VolumeElementTrait, SimulationControl>& volume_element_solver =
              solver.*SolverDevice<SimulationControl>::template getVolumeElement<VolumeElementTrait>();
          Device::StaticVector<Real, VolumeElementTrait::kDimension> volume_local_coordinate;
          for (Isize m = 0; m < VolumeElementTrait::kDimension; m++) {
            volume_local_coordinate(m) = interface_volume_local_coordinate(m, j);
          }
          Device::StaticVector<Real, VolumeElementTrait::kAllBasisFunctionNumber> interface_volume_basis_function;
          volume_element_mesh.computeLagrangeValue(volume_local_coordinate, interface_volume_basis_function);
          Device::View<
              Device::Vector<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>>
              interface_conserved_variable_gradient = this->interface_right_conserved_variable_gradient_.slice(
                  i, 2 * this->interface_number_,
                  Device::Slice<SimulationControl::kConservedVariableNumber * SimulationControl::kDimension>::all(),
                  Device::Slice<1>::seqN(j));
          if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR1) {
            const Device::View<
                const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                     VolumeElementTrait::kAllBasisFunctionNumber>>
                variable_gradient_basis_function_coefficient =
                    volume_element_solver.variable_gradient_basis_function_coefficient_.view(
                        interface_parent.index_, volume_element_solver.number_);
            for (Isize m = 0; m < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension; m++) {
              Real sum = 0.0_r;
              for (Isize n = 0; n < VolumeElementTrait::kAllBasisFunctionNumber; n++) {
                sum += variable_gradient_basis_function_coefficient(m, n) * interface_volume_basis_function(n);
              }
              interface_conserved_variable_gradient(m) = sum;
            }
          } else if constexpr (SimulationControl::kViscousFlux == ViscousFluxEnum::BR2) {
            const Isize node_offset =
                VolumeElementTrait::kAdjacencyNodeSequence[static_cast<Usize>(interface_parent.adjacency_sequence_)];
            const Device::View<
                const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                     VolumeElementTrait::kAllBasisFunctionNumber>>
                variable_volume_gradient_basis_function_coefficient =
                    volume_element_solver.variable_volume_gradient_basis_function_coefficient_.view(
                        interface_parent.index_, volume_element_solver.number_);
            const Device::View<
                const Device::Matrix<Real, SimulationControl::kConservedVariableNumber * SimulationControl::kDimension,
                                     VolumeElementTrait::kAllAdjacencyNodeNumber>>
                variable_interface_gradient_basis_function_coefficient =
                    volume_element_solver.variable_interface_gradient_basis_function_coefficient_.view(
                        interface_parent.index_, volume_element_solver.number_);
            for (Isize m = 0; m < SimulationControl::kConservedVariableNumber * SimulationControl::kDimension; m++) {
              Real sum = 0.0_r;
              for (Isize a = 0; a < AdjacencyElementTrait::kAllBasisFunctionNumber; a++) {
                const Isize n = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(node_offset + a)];
                sum += (variable_volume_gradient_basis_function_coefficient(m, n) +
                        variable_interface_gradient_basis_function_coefficient(m, node_offset + a)) *
                       interface_volume_basis_function(n);
              }
              interface_conserved_variable_gradient(m) = sum;
            }
          }
        });
      }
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
