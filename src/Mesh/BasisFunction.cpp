/**
 * @file BasisFunction.cpp
 * @brief The header file of SubrosaDG BasisFunction.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-11-07
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_BASIS_FUNCTION_CPP_
#define SUBROSA_DG_BASIS_FUNCTION_CPP_

#include <gmsh.h>

#include <Eigen/Core>
#include <format>
#include <vector>

#include "Mesh/Polynomial.cpp"
#include "Mesh/Quadrature.cpp"
#include "Solver/SimulationControl.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Enum.cpp"
#include "Utils/Transformation.cpp"

namespace SubrosaDG {

template <ElementEnum ElementType, int PolynomialOrder>
std::vector<double> getLagrangeBasisFunction(const std::vector<double>& local_coordinate, const bool is_gradient) {
  constexpr int kElementGmshTypeNumber{getElementGmshTypeNumber<ElementType, PolynomialOrder>()};
  int num_components;
  std::vector<double> basis_functions;
  int num_orientations;
  gmsh::model::mesh::getBasisFunctions(kElementGmshTypeNumber, local_coordinate,
                                       std::format("{}Lagrange{}", is_gradient ? "Grad" : "", PolynomialOrder),
                                       num_components, basis_functions, num_orientations);
  return basis_functions;
}

template <typename ElementTrait>
struct ElementBasisFunction {
  Eigen::Matrix<Real, ElementTrait::kDimension, ElementTrait::kBasicNodeNumber> lagrange_basic_node_coordinate_;
  Eigen::Matrix<Real, ElementTrait::kDimension, ElementTrait::kAllNodeNumber> lagrange_node_coordinate_;
  Eigen::Matrix<Isize, ElementTrait::kDimension, ElementTrait::kBasisFunctionNumber> lagrange_monomial_;
  Eigen::Matrix<Real, ElementTrait::kBasisFunctionNumber, ElementTrait::kBasisFunctionNumber>
      lagrange_coefficient_matrix_;

  ElementBasisFunction() {
    using LagrangeBasis = Lagrange<ElementTrait::kElementType, ElementTrait::kPolynomialOrder>;
    const std::vector<Real> points{LagrangeBasis::points()};
    for (Isize i = 0; i < ElementTrait::kBasicNodeNumber; i++) {
      for (Isize j = 0; j < ElementTrait::kDimension; j++) {
        this->lagrange_basic_node_coordinate_(j, i) = points[static_cast<Usize>(i * ElementTrait::kDimension + j)];
      }
    }
    for (Isize i = 0; i < ElementTrait::kAllNodeNumber; i++) {
      for (Isize j = 0; j < ElementTrait::kDimension; j++) {
        this->lagrange_node_coordinate_(j, i) = points[static_cast<Usize>(i * ElementTrait::kDimension + j)];
      }
    }
    std::vector<Isize> monomials{LagrangeBasis::monomials()};
    for (Isize i = 0; i < ElementTrait::kBasisFunctionNumber; i++) {
      for (Isize j = 0; j < ElementTrait::kDimension; j++) {
        this->lagrange_monomial_(j, i) = monomials[static_cast<Usize>(i * ElementTrait::kDimension + j)];
      }
    }
    Eigen::Matrix<Real, ElementTrait::kBasisFunctionNumber, ElementTrait::kBasisFunctionNumber> vandermonde_matrix;
    for (Isize i = 0; i < ElementTrait::kBasisFunctionNumber; i++) {
      for (Isize j = 0; j < ElementTrait::kBasisFunctionNumber; j++) {
        vandermonde_matrix(i, j) =
            LagrangeBasis::monomialValue(this->lagrange_node_coordinate_.col(i), this->lagrange_monomial_, j);
      }
    }
    this->lagrange_coefficient_matrix_ = vandermonde_matrix.inverse();
  }
};

template <typename ElementTrait>
struct ElementBasisFunctionDevice {
  Device::Matrix<Real, ElementTrait::kDimension, ElementTrait::kBasicNodeNumber> lagrange_basic_node_coordinate_;
  Device::Matrix<Real, ElementTrait::kDimension, ElementTrait::kAllNodeNumber> lagrange_node_coordinate_;
  Device::Matrix<Isize, ElementTrait::kDimension, ElementTrait::kBasisFunctionNumber> lagrange_monomial_;
  Device::Matrix<Real, ElementTrait::kBasisFunctionNumber, ElementTrait::kBasisFunctionNumber>
      lagrange_coefficient_matrix_;

  void transferElementBasisFunctionToDevice(const ElementBasisFunction<ElementTrait>& element_basis_function) {
    Utils::transferToDevice(element_basis_function.lagrange_basic_node_coordinate_,
                            this->lagrange_basic_node_coordinate_);
    Utils::transferToDevice(element_basis_function.lagrange_node_coordinate_, this->lagrange_node_coordinate_);
    Utils::transferToDevice(element_basis_function.lagrange_monomial_, this->lagrange_monomial_);
    Utils::transferToDevice(element_basis_function.lagrange_coefficient_matrix_, this->lagrange_coefficient_matrix_);
  }
};

template <typename VolumeElementTrait>
struct VolumeElementBasisFunction : ElementBasisFunction<VolumeElementTrait> {
  Eigen::Matrix<Real, VolumeElementTrait::kQuadratureNumber, VolumeElementTrait::kBasisFunctionNumber>
      nodal_basis_function_;
  Eigen::Matrix<Real, VolumeElementTrait::kDimension * VolumeElementTrait::kQuadratureNumber,
                VolumeElementTrait::kBasisFunctionNumber>
      nodal_gradient_basis_function_;
  // Each face stores a column-major (quadrature points x face nodes) trace block.
  Eigen::Vector<Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber> nodal_adjacency_basis_function_;
  Eigen::Matrix<Real, VolumeElementTrait::kBasisFunctionNumber, VolumeElementTrait::kBasisFunctionNumber>
      nodal_least_squares_inverse_;

  template <typename AdjacencyElementTrait>
  std::vector<double> getVolumeElementPerAdjacencyBasisFunction(
      const Eigen::Matrix<Real, VolumeElementTrait::kDimension, AdjacencyElementTrait::kBasicNodeNumber>&
          adjacency_basic_node_coordinate) {
    const auto& [local_coordinate, weights] =
        getGaussQuadrature<AdjacencyElementTrait::kElementType, AdjacencyElementTrait::kQuadratureOrder>();
    std::vector<double> basis_functions{
        getLagrangeBasisFunction<AdjacencyElementTrait::kElementType, 1>(local_coordinate, false)};
    constexpr int kAdjacencyElementP1BasisFunctionNumber =
        getElementBasisFunctionNumber<AdjacencyElementTrait::kElementType, 1>();
    Eigen::Matrix<Real, AdjacencyElementTrait::kQuadratureNumber, kAdjacencyElementP1BasisFunctionNumber>
        adjacency_basis_function_value;
    for (Isize i = 0; i < AdjacencyElementTrait::kQuadratureNumber; i++) {
      for (Isize j = 0; j < kAdjacencyElementP1BasisFunctionNumber; j++) {
        adjacency_basis_function_value(i, j) =
            static_cast<Real>(basis_functions[static_cast<Usize>(i * kAdjacencyElementP1BasisFunctionNumber + j)]);
      }
    }
    Eigen::Matrix<Real, 3, AdjacencyElementTrait::kQuadratureNumber> volume_local_coordinate{
        Eigen::Matrix<Real, 3, AdjacencyElementTrait::kQuadratureNumber>::Zero()};
    volume_local_coordinate(Eigen::seqN(Eigen::fix<0>, Eigen::fix<VolumeElementTrait::kDimension>),
                            Eigen::placeholders::all) =
        adjacency_basic_node_coordinate * adjacency_basis_function_value.transpose();
    Eigen::Matrix<double, 3, AdjacencyElementTrait::kQuadratureNumber> adjacency_local_coord_double =
        volume_local_coordinate.template cast<double>();
    return getLagrangeBasisFunction<VolumeElementTrait::kElementType, VolumeElementTrait::kPolynomialOrder>(
        {adjacency_local_coord_double.data(),
         adjacency_local_coord_double.data() + adjacency_local_coord_double.size()},
        false);
  }

  VolumeElementBasisFunction() {
    const auto& [local_coordinate, weights] =
        getGaussQuadrature<VolumeElementTrait::kElementType, VolumeElementTrait::kQuadratureOrder>();
    std::vector<double> nodal_basis_functions{
        getLagrangeBasisFunction<VolumeElementTrait::kElementType, VolumeElementTrait::kPolynomialOrder>(
            local_coordinate, false)};
    for (Isize i = 0; i < VolumeElementTrait::kQuadratureNumber; i++) {
      for (Isize j = 0; j < VolumeElementTrait::kBasisFunctionNumber; j++) {
        this->nodal_basis_function_(i, j) = static_cast<Real>(
            nodal_basis_functions[static_cast<Usize>(i * VolumeElementTrait::kBasisFunctionNumber + j)]);
      }
    }
    this->nodal_least_squares_inverse_ =
        (this->nodal_basis_function_.transpose() * this->nodal_basis_function_).inverse();
    std::vector<double> nodal_gradient_basis_functions{
        getLagrangeBasisFunction<VolumeElementTrait::kElementType, VolumeElementTrait::kPolynomialOrder>(
            local_coordinate, true)};
    for (Isize i = 0; i < VolumeElementTrait::kQuadratureNumber; i++) {
      for (Isize j = 0; j < VolumeElementTrait::kBasisFunctionNumber; j++) {
        for (Isize k = 0; k < VolumeElementTrait::kDimension; k++) {
          this->nodal_gradient_basis_function_(i * VolumeElementTrait::kDimension + k, j) =
              static_cast<Real>(nodal_gradient_basis_functions[static_cast<Usize>(
                  (i * VolumeElementTrait::kBasisFunctionNumber + j) * 3 + k)]);
        }
      }
    }
    static_for<VolumeElementTrait::kAdjacencyNumber>([this]<Usize I>() {
      using FaceTrait =
          AdjacencyElementTrait<VolumeElementTrait::kPerAdjacencyType[I], VolumeElementTrait::kPolynomialOrder>;
      Eigen::Matrix<Real, VolumeElementTrait::kDimension, FaceTrait::kBasicNodeNumber> adjacency_basic_node_coordinate;
      for (Isize j = 0; j < FaceTrait::kBasicNodeNumber; j++) {
        adjacency_basic_node_coordinate.col(j) =
            this->lagrange_basic_node_coordinate_.col(VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(
                VolumeElementTrait::kAdjacencyNodeSequence[I] + j)]);
      }
      const std::vector<double> nodal_adjacency_basis_function{
          this->getVolumeElementPerAdjacencyBasisFunction<FaceTrait>(adjacency_basic_node_coordinate)};
      for (Isize a = 0; a < FaceTrait::kBasisFunctionNumber; a++) {
        const Isize n = VolumeElementTrait::kPerAdjacencyNodeIndex[static_cast<Usize>(
            VolumeElementTrait::kAdjacencyNodeSequence[I] + a)];
        for (Isize j = 0; j < FaceTrait::kQuadratureNumber; j++) {
          this->nodal_adjacency_basis_function_(VolumeElementTrait::kAdjacencyBasisValueSequence[I] +
                                                a * FaceTrait::kQuadratureNumber + j) =
              static_cast<Real>(
                  nodal_adjacency_basis_function[static_cast<Usize>(j * VolumeElementTrait::kBasisFunctionNumber + n)]);
        }
      }
    });
  }
};

template <typename VolumeElementTrait>
struct VolumeElementBasisFunctionDevice : ElementBasisFunctionDevice<VolumeElementTrait> {
  Device::Matrix<Real, VolumeElementTrait::kQuadratureNumber, VolumeElementTrait::kBasisFunctionNumber>
      nodal_basis_function_;
  Device::Matrix<Real, VolumeElementTrait::kDimension * VolumeElementTrait::kQuadratureNumber,
                 VolumeElementTrait::kBasisFunctionNumber>
      nodal_gradient_basis_function_;
  Device::Matrix<Real, VolumeElementTrait::kBasisFunctionNumber,
                 VolumeElementTrait::kDimension * VolumeElementTrait::kQuadratureNumber>
      nodal_gradient_basis_function_transpose_;
  Device::Vector<Real, VolumeElementTrait::kAllAdjacencyBasisValueNumber> nodal_adjacency_basis_function_;
  Device::Matrix<Real, VolumeElementTrait::kBasisFunctionNumber, VolumeElementTrait::kBasisFunctionNumber>
      nodal_least_squares_inverse_;

  void transferVolumeElementBasisFunctionToDevice(
      const VolumeElementBasisFunction<VolumeElementTrait>& volume_element_basis_function) {
    this->ElementBasisFunctionDevice<VolumeElementTrait>::transferElementBasisFunctionToDevice(
        static_cast<const ElementBasisFunction<VolumeElementTrait>&>(volume_element_basis_function));
    Utils::transferToDevice(volume_element_basis_function.nodal_basis_function_, this->nodal_basis_function_);
    Utils::transferToDevice(volume_element_basis_function.nodal_gradient_basis_function_,
                            this->nodal_gradient_basis_function_);
    Utils::transferToDevice<Real, VolumeElementTrait::kBasisFunctionNumber,
                            VolumeElementTrait::kDimension * VolumeElementTrait::kQuadratureNumber>(
        volume_element_basis_function.nodal_gradient_basis_function_.transpose(),
        this->nodal_gradient_basis_function_transpose_);
    Utils::transferToDevice(volume_element_basis_function.nodal_adjacency_basis_function_,
                            this->nodal_adjacency_basis_function_);
    Utils::transferToDevice(volume_element_basis_function.nodal_least_squares_inverse_,
                            this->nodal_least_squares_inverse_);
  }
};

template <typename AdjacencyElementTrait>
struct AdjacencyElementBasisFunction : ElementBasisFunction<AdjacencyElementTrait> {
  Eigen::Matrix<Real, AdjacencyElementTrait::kQuadratureNumber, AdjacencyElementTrait::kBasisFunctionNumber>
      nodal_basis_function_;
  Eigen::Matrix<Real, AdjacencyElementTrait::kDimension * AdjacencyElementTrait::kQuadratureNumber,
                AdjacencyElementTrait::kBasisFunctionNumber>
      nodal_gradient_basis_function_;

  AdjacencyElementBasisFunction() {
    const auto& [local_coordinate, weights] =
        getGaussQuadrature<AdjacencyElementTrait::kElementType, AdjacencyElementTrait::kQuadratureOrder>();
    std::vector<double> nodal_basis_functions{
        getLagrangeBasisFunction<AdjacencyElementTrait::kElementType, AdjacencyElementTrait::kPolynomialOrder>(
            local_coordinate, false)};
    for (Isize i = 0; i < AdjacencyElementTrait::kQuadratureNumber; i++) {
      for (Isize j = 0; j < AdjacencyElementTrait::kBasisFunctionNumber; j++) {
        this->nodal_basis_function_(i, j) = static_cast<Real>(
            nodal_basis_functions[static_cast<Usize>(i * AdjacencyElementTrait::kBasisFunctionNumber + j)]);
      }
    }
    std::vector<double> gradient_basis_functions{
        getLagrangeBasisFunction<AdjacencyElementTrait::kElementType, AdjacencyElementTrait::kPolynomialOrder>(
            local_coordinate, true)};
    for (Isize i = 0; i < AdjacencyElementTrait::kQuadratureNumber; i++) {
      for (Isize j = 0; j < AdjacencyElementTrait::kBasisFunctionNumber; j++) {
        for (Isize k = 0; k < AdjacencyElementTrait::kDimension; k++) {
          this->nodal_gradient_basis_function_(i * AdjacencyElementTrait::kDimension + k, j) =
              static_cast<Real>(gradient_basis_functions[static_cast<Usize>(
                  (i * AdjacencyElementTrait::kBasisFunctionNumber + j) * 3 + k)]);
        }
      }
    }
  }
};

template <typename AdjacencyElementTrait>
struct AdjacencyElementBasisFunctionDevice : ElementBasisFunctionDevice<AdjacencyElementTrait> {
  Device::Matrix<Real, AdjacencyElementTrait::kQuadratureNumber, AdjacencyElementTrait::kBasisFunctionNumber>
      nodal_basis_function_;
  Device::Matrix<Real, AdjacencyElementTrait::kDimension * AdjacencyElementTrait::kQuadratureNumber,
                 AdjacencyElementTrait::kBasisFunctionNumber>
      nodal_gradient_basis_function_;

  void transferAdjacencyElementBasisFunctionToDevice(
      const AdjacencyElementBasisFunction<AdjacencyElementTrait>& adjacency_element_basis_function) {
    this->ElementBasisFunctionDevice<AdjacencyElementTrait>::transferElementBasisFunctionToDevice(
        static_cast<const ElementBasisFunction<AdjacencyElementTrait>&>(adjacency_element_basis_function));
    Utils::transferToDevice(adjacency_element_basis_function.nodal_basis_function_, this->nodal_basis_function_);
    Utils::transferToDevice(adjacency_element_basis_function.nodal_gradient_basis_function_,
                            this->nodal_gradient_basis_function_);
  }
};

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_BASIS_FUNCTION_CPP_
