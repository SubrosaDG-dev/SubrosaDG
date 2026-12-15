/**
 * @file Geometry.cpp
 * @brief The header file of SubrosaDG Geometry.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-12-17
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_GEOMETRY_CPP_
#define SUBROSA_DG_GEOMETRY_CPP_

#include <oneapi/tbb.h>

#include <Eigen/Core>
#include <sycl/sycl.hpp>

#include "Mesh/ReadControl.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Concept.cpp"
#include "Utils/Constant.cpp"
#include "Utils/WorkGroup.cpp"

namespace SubrosaDG {

template <typename VolumeElementTrait>
inline void VolumeElementMesh<VolumeElementTrait>::computeVolumeElementQuadratureNodeCoordinate() {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      for (Isize j = 0; j < VolumeElementTrait::kQuadratureNumber; j++) {
        this->quadrature_node_coordinate_(i).col(j) =
            this->node_coordinate_(i) * this->nodal_basis_function_.row(j).transpose();
      }
    }
  });
}

template <typename VolumeElementTrait>
inline void VolumeElementMesh<VolumeElementTrait>::computeVolumeElementJacobian() {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      Eigen::Matrix<Real, VolumeElementTrait::kDimension, VolumeElementTrait::kDimension> jacobian;
      Real jacobian_determinant;
      Eigen::Matrix<Real, VolumeElementTrait::kDimension, VolumeElementTrait::kDimension>
          jacobian_inverse_multiply_determinate;
      for (Isize j = 0; j < VolumeElementTrait::kQuadratureNumber; j++) {
        jacobian.noalias() =
            this->node_coordinate_(i) *
            this->nodal_gradient_basis_function_(Eigen::seqN(j, Eigen::fix<VolumeElementTrait::kDimension>,
                                                             Eigen::fix<VolumeElementTrait::kQuadratureNumber>),
                                                 Eigen::placeholders::all)
                .transpose();
        if constexpr (Is1dElement<VolumeElementTrait>) {
          jacobian_determinant = jacobian(0, 0);
          jacobian_inverse_multiply_determinate(0, 0) = 1.0_r;
        } else if constexpr (Is2dElement<VolumeElementTrait>) {
          jacobian_determinant = jacobian(0, 0) * jacobian(1, 1) - jacobian(0, 1) * jacobian(1, 0);
          jacobian_inverse_multiply_determinate(0, 0) = jacobian(1, 1);
          jacobian_inverse_multiply_determinate(0, 1) = -jacobian(0, 1);
          jacobian_inverse_multiply_determinate(1, 0) = -jacobian(1, 0);
          jacobian_inverse_multiply_determinate(1, 1) = jacobian(0, 0);
        } else if constexpr (Is3dElement<VolumeElementTrait>) {
          // The inverse of the Jacobian matrix is computed by the cofactor method for better performance than the
          // LU decomposition.
          jacobian_inverse_multiply_determinate.row(0) = jacobian.col(1).cross(jacobian.col(2));
          jacobian_inverse_multiply_determinate.row(1) = jacobian.col(2).cross(jacobian.col(0));
          jacobian_inverse_multiply_determinate.row(2) = jacobian.col(0).cross(jacobian.col(1));
          jacobian_determinant = jacobian_inverse_multiply_determinate.row(0) * jacobian.col(0);
        }
        this->jacobian_determinant_multiply_weight_(i)(j) = jacobian_determinant * this->quadrature_weight_(j);
        this->jacobian_transpose_inverse_multiply_determinate_and_weight_(i)(
                Eigen::placeholders::all,
                Eigen::seqN(j * VolumeElementTrait::kDimension, Eigen::fix<VolumeElementTrait::kDimension>))
            .noalias() = jacobian_inverse_multiply_determinate.transpose() * this->quadrature_weight_(j);
      }
      if (i >= this->static_number_) {
        this->jacobian_transpose_inverse_multiply_determinate_and_weight_initial_(i - this->static_number_) =
            this->jacobian_transpose_inverse_multiply_determinate_and_weight_(i);
      }
    }
  });
}

template <typename VolumeElementTrait>
inline void VolumeElementMesh<VolumeElementTrait>::rotateVolumeElementJacobian(
    const Eigen::Matrix<Real, VolumeElementTrait::kDimension, VolumeElementTrait::kDimension>& rotation_matrix) {
  if (this->rotate_number_ == 0) {
    return;
  }
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, this->rotate_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          this->jacobian_transpose_inverse_multiply_determinate_and_weight_(i + this->static_number_).noalias() =
              rotation_matrix * this->jacobian_transpose_inverse_multiply_determinate_and_weight_initial_(i);
        }
      });
}

template <typename VolumeElementTrait>
inline void VolumeElementMeshDevice<VolumeElementTrait>::rotateVolumeElementJacobian(
    const Device::Matrix<Real, VolumeElementTrait::kDimension, VolumeElementTrait::kDimension>& rotation_matrix) {
  if (this->rotate_number_ == 0) {
    return;
  }
  using WorkGroup = Device::VolumeWorkGroup<VolumeElementTrait::kQuadratureNumber>;
  constexpr Isize kSpaceDimension = VolumeElementTrait::kDimension;
  constexpr Isize kMetricColumnNumber = kSpaceDimension * VolumeElementTrait::kQuadratureNumber;
  const Isize rotate_number = this->rotate_number_;
  const Isize static_number = this->static_number_;
  const Isize element_number = this->number_;
  const Device::DenseMatrixView<const Real, kSpaceDimension, kSpaceDimension> rotation_matrix_view =
      rotation_matrix.view();
  const Device::ArrayView<const Real, kSpaceDimension, kMetricColumnNumber> jacobian_initial_array =
      this->jacobian_transpose_inverse_multiply_determinate_and_weight_initial_.view();
  const Device::ArrayView<Real, kSpaceDimension, kMetricColumnNumber> jacobian_current_array =
      this->jacobian_transpose_inverse_multiply_determinate_and_weight_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    cgh.parallel_for(WorkGroup::getNdRange(rotate_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, rotate_number};
      if (!work_item.isValid() || work_item.local_thread_ >= kMetricColumnNumber) {
        return;
      }
      const Isize rotate_index = work_item.element_index_;
      const Isize element_index = rotate_index + static_number;
      Device::StaticMatrix<Real, kSpaceDimension, kSpaceDimension> rotation;
      for (Isize m = 0; m < kSpaceDimension; m++) {
        for (Isize n = 0; n < kSpaceDimension; n++) {
          rotation(m, n) = rotation_matrix_view(m, n);
        }
      }
      const Device::MatrixView<const Real, kSpaceDimension, kMetricColumnNumber> jacobian_initial =
          jacobian_initial_array.view(rotate_index, rotate_number);
      const Device::MatrixView<Real, kSpaceDimension, kMetricColumnNumber> jacobian_current =
          jacobian_current_array.view(element_index, element_number);
      for (Isize col = work_item.local_thread_; col < kMetricColumnNumber; col += WorkGroup::kThreadPerElement) {
        Device::StaticVector<Real, kSpaceDimension> initial_column;
        for (Isize n = 0; n < kSpaceDimension; n++) {
          initial_column(n) = jacobian_initial(n, col);
        }
        for (Isize m = 0; m < kSpaceDimension; m++) {
          Real sum = 0.0_r;
          for (Isize n = 0; n < kSpaceDimension; n++) {
            sum += rotation(m, n) * initial_column(n);
          }
          jacobian_current(m, col) = sum;
        }
      }
    });
  });
}

template <typename VolumeElementTrait>
inline void VolumeElementMesh<VolumeElementTrait>::computeVolumeElementLocalMassMatrixInverse() {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      this->local_mass_matrix_inverse_(i).noalias() =
          (this->nodal_basis_function_.transpose() *
           (this->nodal_basis_function_.array().colwise() * this->jacobian_determinant_multiply_weight_(i).array())
               .matrix())
              .inverse();
    }
  });
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMesh<AdjacencyElementTrait>::computeAdjacencyElementQuadratureNodeCoordinate() {
  if (this->number_ == 0) {
    return;
  }
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
        this->quadrature_node_coordinate_(i).col(j) =
            this->node_coordinate_(i) * this->nodal_basis_function_.row(j).transpose();
      }
    }
  });
  if (this->rotate_number_ > 0) {
    tbb::parallel_for(tbb::blocked_range<Isize>(0, this->rotate_number_),
                      [&](const tbb::blocked_range<Isize>& range) -> void {
                        for (Isize i = range.begin(); i != range.end(); i++) {
                          this->quadrature_node_coordinate_initial_(i) =
                              this->quadrature_node_coordinate_(this->getRotateElementIndex(i));
                        }
                      });
  }
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMesh<AdjacencyElementTrait>::computeAdjacencyElementJacobianDeterminant() {
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      if constexpr (Is0dElement<AdjacencyElementTrait>) {
        this->jacobian_determinant_multiply_weight_(i)(0) = 1.0_r * this->quadrature_weight_(0);
      } else {
        Eigen::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kDimension> jacobian;
        Real jacobian_determinant;
        for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
          jacobian.noalias() =
              this->node_coordinate_(i) *
              this->nodal_gradient_basis_function_(Eigen::seqN(j, Eigen::fix<AdjacencyElementTrait::kDimension>,
                                                               Eigen::fix<AdjacencyElementTrait::kQuadratureNumber>),
                                                   Eigen::placeholders::all)
                  .transpose();
          if constexpr (Is1dElement<AdjacencyElementTrait>) {
            jacobian_determinant = jacobian.norm();
          } else if constexpr (Is2dElement<AdjacencyElementTrait>) {
            jacobian_determinant = jacobian.col(0).cross(jacobian.col(1)).norm();
          }
          this->jacobian_determinant_multiply_weight_(i)(j) = jacobian_determinant * this->quadrature_weight_(j);
        }
      }
    }
  });
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMesh<AdjacencyElementTrait>::computeAdjacencyElementNormalVector() {
  if (this->number_ == 0) {
    return;
  }
  tbb::parallel_for(tbb::blocked_range<Isize>(0, this->number_), [&](const tbb::blocked_range<Isize>& range) -> void {
    for (Isize i = range.begin(); i != range.end(); i++) {
      if constexpr (Is0dElement<AdjacencyElementTrait>) {
        const Isize adjacency_sequence = this->left_parent_(i).adjacency_sequence_;
        if (adjacency_sequence == 0) {
          this->normal_vector_(i)(0, 0) = -1.0_r;
        } else if (adjacency_sequence == 1) {
          this->normal_vector_(i)(0, 0) = 1.0_r;
        }
      } else if constexpr (Is1dElement<AdjacencyElementTrait>) {
        for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
          this->normal_vector_(i)(0, j) =
              this->nodal_gradient_basis_function_.row(j) * this->node_coordinate_(i).row(1).transpose();
          this->normal_vector_(i)(1, j) =
              -this->nodal_gradient_basis_function_.row(j) * this->node_coordinate_(i).row(0).transpose();
          this->normal_vector_(i).col(j).normalize();
        }
      } else if constexpr (Is2dElement<AdjacencyElementTrait>) {
        for (Isize j = 0; j < AdjacencyElementTrait::kQuadratureNumber; j++) {
          const Eigen::Vector<Real, AdjacencyElementTrait::kDimension + 1> partial_xi =
              this->nodal_gradient_basis_function_.row(j) * this->node_coordinate_(i).transpose();
          const Eigen::Vector<Real, AdjacencyElementTrait::kDimension + 1> partial_eta =
              this->nodal_gradient_basis_function_.row(AdjacencyElementTrait::kQuadratureNumber + j) *
              this->node_coordinate_(i).transpose();
          this->normal_vector_(i).col(j) = partial_xi.cross(partial_eta).normalized();
        }
      }
    }
  });
  if (this->rotate_number_ > 0) {
    tbb::parallel_for(tbb::blocked_range<Isize>(0, this->rotate_number_),
                      [&](const tbb::blocked_range<Isize>& range) -> void {
                        for (Isize i = range.begin(); i != range.end(); i++) {
                          this->normal_vector_initial_(i) = this->normal_vector_(this->getRotateElementIndex(i));
                        }
                      });
  }
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMesh<AdjacencyElementTrait>::rotateAdjacencyElementGeometry(
    const Eigen::Vector<Real, AdjacencyElementTrait::kDimension + 1>& rotation_center,
    const Eigen::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kDimension + 1>&
        rotation_matrix) {
  if (this->rotate_number_ == 0) {
    return;
  }
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, this->rotate_number_), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          const Isize element_index = this->getRotateElementIndex(i);
          this->quadrature_node_coordinate_(element_index).noalias() =
              (rotation_matrix * (this->quadrature_node_coordinate_initial_(i).colwise() - rotation_center)).colwise() +
              rotation_center;
          this->normal_vector_(element_index).noalias() = rotation_matrix * this->normal_vector_initial_(i);
        }
      });
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMeshDevice<AdjacencyElementTrait>::rotateAdjacencyElementGeometry(
    const Device::Vector<Real, AdjacencyElementTrait::kDimension + 1>& rotation_center,
    const Device::Matrix<Real, AdjacencyElementTrait::kDimension + 1, AdjacencyElementTrait::kDimension + 1>&
        rotation_matrix) {
  if (this->rotate_number_ == 0) {
    return;
  }
  using WorkGroup = Device::AdjacencyWorkGroup<AdjacencyElementTrait::kQuadratureNumber>;
  constexpr Isize kSpaceDimension = AdjacencyElementTrait::kDimension + 1;
  const Isize rotate_number = this->rotate_number_;
  const Isize element_number = this->number_;
  const AdjacencyRotateIndexViewDevice rotate_index_view = this->rotateIndexView();
  const Device::DenseVectorView<const Real, kSpaceDimension> rotation_center_view = rotation_center.view();
  const Device::DenseMatrixView<const Real, kSpaceDimension, kSpaceDimension> rotation_matrix_view =
      rotation_matrix.view();
  const Device::ArrayView<const Real, kSpaceDimension, AdjacencyElementTrait::kQuadratureNumber>
      quadrature_node_coordinate_initial_array = this->quadrature_node_coordinate_initial_.view();
  const Device::ArrayView<Real, kSpaceDimension, AdjacencyElementTrait::kQuadratureNumber>
      quadrature_node_coordinate_array = this->quadrature_node_coordinate_.view();
  const Device::ArrayView<const Real, kSpaceDimension, AdjacencyElementTrait::kQuadratureNumber>
      normal_vector_initial_array = this->normal_vector_initial_.view();
  const Device::ArrayView<Real, kSpaceDimension, AdjacencyElementTrait::kQuadratureNumber> normal_vector_array =
      this->normal_vector_.view();
  queue.submit([&](sycl::handler& cgh) -> void {
    cgh.parallel_for(WorkGroup::getNdRange(rotate_number), [=](sycl::nd_item<1> index) -> void {
      const typename WorkGroup::WorkItem work_item{index, rotate_number};
      if (!work_item.isValid() || work_item.local_thread_ >= AdjacencyElementTrait::kQuadratureNumber) {
        return;
      }
      const Isize rotate_index = work_item.element_index_;
      const Isize element_index = rotate_index_view.getRotateElementIndex(rotate_index);
      Device::StaticVector<Real, kSpaceDimension> center;
      Device::StaticMatrix<Real, kSpaceDimension, kSpaceDimension> rotation;
      for (Isize m = 0; m < kSpaceDimension; m++) {
        center(m) = rotation_center_view(m);
        for (Isize n = 0; n < kSpaceDimension; n++) {
          rotation(m, n) = rotation_matrix_view(m, n);
        }
      }
      const Device::MatrixView<const Real, kSpaceDimension, AdjacencyElementTrait::kQuadratureNumber>
          quadrature_node_coordinate_initial =
              quadrature_node_coordinate_initial_array.view(rotate_index, rotate_number);
      const Device::MatrixView<Real, kSpaceDimension, AdjacencyElementTrait::kQuadratureNumber>
          quadrature_node_coordinate = quadrature_node_coordinate_array.view(element_index, element_number);
      const Device::MatrixView<const Real, kSpaceDimension, AdjacencyElementTrait::kQuadratureNumber>
          normal_vector_initial = normal_vector_initial_array.view(rotate_index, rotate_number);
      const Device::MatrixView<Real, kSpaceDimension, AdjacencyElementTrait::kQuadratureNumber> normal_vector =
          normal_vector_array.view(element_index, element_number);
      for (Isize j = work_item.local_thread_; j < AdjacencyElementTrait::kQuadratureNumber;
           j += WorkGroup::kThreadPerElement) {
        Device::StaticVector<Real, kSpaceDimension> initial_offset;
        Device::StaticVector<Real, kSpaceDimension> initial_normal;
        for (Isize n = 0; n < kSpaceDimension; n++) {
          initial_offset(n) = quadrature_node_coordinate_initial(n, j) - center(n);
          initial_normal(n) = normal_vector_initial(n, j);
        }
        for (Isize m = 0; m < kSpaceDimension; m++) {
          Real rotated_coordinate = center(m);
          Real rotated_normal = 0.0_r;
          for (Isize n = 0; n < kSpaceDimension; n++) {
            rotated_coordinate += rotation(m, n) * initial_offset(n);
            rotated_normal += rotation(m, n) * initial_normal(n);
          }
          quadrature_node_coordinate(m, j) = rotated_coordinate;
          normal_vector(m, j) = rotated_normal;
        }
      }
    });
  });
}

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_GEOMETRY_CPP_
