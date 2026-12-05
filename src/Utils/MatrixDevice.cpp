/**
 * @file MatrixDevice.cpp
 * @brief The head file of SubrosaDG device matrix.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2025-12-18
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_MATRIX_DEVICE_CPP_
#define SUBROSA_DG_MATRIX_DEVICE_CPP_

#include <cstddef>
#include <sycl/sycl.hpp>
#include <type_traits>

#include "Utils/BasicDataType.cpp"
#include "Utils/Constant.cpp"

namespace SubrosaDG::Device {

// NOLINTBEGIN(readability-identifier-naming)

[[maybe_unused]] constexpr int Dynamic = -1;

[[maybe_unused]] constexpr bool Transpose = true;
[[maybe_unused]] constexpr bool NoTranspose = false;

template <typename T, typename = void>
struct ScalarOf {
  using Type = T;
};

template <typename T>
struct ScalarOf<T, std::void_t<typename T::Scalar>> {
  using Type = T::Scalar;
};

template <typename T>
concept HasScalar = requires { typename T::Scalar; };

template <typename Scalar_, int Rows_, int Cols_>
struct StaticMatrix;

template <int Extent>
struct Slice {
  const Isize start_;

  static constexpr Slice all() { return Slice{.start_ = 0}; }

  static constexpr Slice seqN(const Isize start) { return Slice{.start_ = start}; }

  [[nodiscard]] constexpr Isize index(const Isize offset) const { return this->start_ + offset; }
};

template <typename T>
struct View {
  using Scalar = T::Scalar;
  using Pointer = std::conditional_t<std::is_const_v<T>, const Scalar*, Scalar*>;
  static constexpr int Rows = T::Rows;
  static constexpr int Cols = T::Cols;

  Pointer data_;
  const Isize outer_stride_;
  const Isize inner_stride_;

  View(Pointer data, const Isize outer_stride, const Isize inner_stride)
      : data_(data), outer_stride_(outer_stride), inner_stride_(inner_stride) {}

  [[nodiscard]] constexpr Isize rows() const { return Rows; }

  [[nodiscard]] constexpr Isize cols() const { return Cols; }

  Scalar& operator()(const Isize row, const Isize col = 0)
    requires(!std::is_const_v<T>)
  {
    return this->data_[row * this->inner_stride_ + col * this->outer_stride_];
  }

  const Scalar& operator()(const Isize row, const Isize col = 0) const {
    return this->data_[row * this->inner_stride_ + col * this->outer_stride_];
  }

  void setZero()
    requires(!std::is_const_v<T>)
  {
    for (Isize m = 0; m < Rows; m++) {
      for (Isize n = 0; n < Cols; n++) {
        (*this)(m, n) = Scalar(0);
      }
    }
  }

  Scalar squaredNorm() const {
    Scalar result = Scalar(0);
    for (Isize m = 0; m < Rows; m++) {
      for (Isize n = 0; n < Cols; n++) {
        result += (*this)(m, n) * (*this)(m, n);
      }
    }
    return result;
  }

  template <int NewRows, int NewCols = 1>
  [[nodiscard]] View<StaticMatrix<Scalar, NewRows, NewCols>> reshaped()
    requires(!std::is_const_v<T>)
  {
    return View<StaticMatrix<Scalar, NewRows, NewCols>>{this->data_, this->inner_stride_ * NewRows,
                                                        this->inner_stride_};
  }

  template <int NewRows, int NewCols = 1>
  [[nodiscard]] View<const StaticMatrix<Scalar, NewRows, NewCols>> reshaped() const {
    return View<const StaticMatrix<Scalar, NewRows, NewCols>>{this->data_, this->inner_stride_ * NewRows,
                                                              this->inner_stride_};
  }
};

template <typename T>
const sycl::stream& operator<<(const sycl::stream& sout, const View<T>& view) {
  for (Isize m = 0; m < view.rows(); m++) {
    for (Isize n = 0; n < view.cols(); n++) {
      sout << view(m, n) << " ";
    }
    sout << sycl::endl;
  }
  return sout;
}

template <typename Scalar_, int Rows_>
using StaticVector = StaticMatrix<Scalar_, Rows_, 1>;

template <typename Scalar_, int Rows_, int Cols_>
struct StaticMatrix {
  using Scalar = Scalar_;
  static constexpr int Rows = Rows_;
  static constexpr int Cols = Cols_;

  Scalar data_[Rows_ * Cols_];

  Scalar* data() { return this->data_; }

  [[nodiscard]] const Scalar* data() const { return this->data_; }

  [[nodiscard]] constexpr Isize rows() const { return Rows_; }

  [[nodiscard]] constexpr Isize cols() const { return Cols_; }

  Scalar& operator()(const Isize row, const Isize col = 0) { return this->data_[row + col * Rows_]; }

  const Scalar& operator()(const Isize row, const Isize col = 0) const { return this->data_[row + col * Rows_]; }

  void setZero() {
    for (Isize m = 0; m < Rows; m++) {
      for (Isize n = 0; n < Cols; n++) {
        (*this)(m, n) = Scalar(0);
      }
    }
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] View<StaticMatrix<Scalar_, SliceRows, SliceCols>> slice(
      const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
      const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) {
    return View<StaticMatrix<Scalar_, SliceRows, SliceCols>>{this->data_ + row_slice.start_ + col_slice.start_ * Rows_,
                                                             Rows_, 1};
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] View<const StaticMatrix<Scalar_, SliceRows, SliceCols>> slice(
      const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
      const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) const {
    return View<const StaticMatrix<Scalar_, SliceRows, SliceCols>>{
        this->data_ + row_slice.start_ + col_slice.start_ * Rows_, Rows_, 1};
  }
};

template <typename Scalar_, int Rows_, int Cols_>
const sycl::stream& operator<<(const sycl::stream& sout, const StaticMatrix<Scalar_, Rows_, Cols_>& matrix) {
  for (Isize m = 0; m < matrix.rows(); m++) {
    for (Isize n = 0; n < matrix.cols(); n++) {
      sout << matrix(m, n) << " ";
    }
    sout << sycl::endl;
  }
  return sout;
}

template <typename Scalar_, int Rows_, int Cols_, int ElementBlock>
struct SharedMatrix {
  using Scalar = Scalar_;
  static constexpr int Rows = Rows_;
  static constexpr int Cols = Cols_;
  static constexpr Isize kElementBlock = ElementBlock;
  static constexpr Usize kBufferSize = static_cast<Usize>(Rows * Cols * ElementBlock);

  const sycl::local_accessor<Scalar, 1>& buffer_;
  const Isize local_element_;

  SharedMatrix(const sycl::local_accessor<Scalar, 1>& buffer, const Isize local_element)
      : buffer_(buffer), local_element_(local_element) {}

  Scalar& operator()(const Isize row, const Isize col) {
    return this->buffer_[static_cast<Usize>((row * Cols + col) * kElementBlock) + this->local_element_];
  }

  const Scalar& operator()(const Isize row, const Isize col) const {
    return this->buffer_[static_cast<Usize>((row * Cols + col) * kElementBlock) + this->local_element_];
  }
};

template <typename Scalar_, int Rows_, int Cols_>
struct Matrix {
  using Scalar = Scalar_;
  static constexpr int Rows = Rows_;
  static constexpr int Cols = Cols_;

  Scalar* data_;

  Matrix() { this->data_ = sycl::malloc_device<Scalar>(Rows * Cols, queue); }

  // ~Matrix() { sycl::free(this->data_, queue); }

  Scalar* data() { return this->data_; }

  [[nodiscard]] const Scalar* data() const { return this->data_; }

  [[nodiscard]] constexpr Isize rows() const { return Rows; }

  [[nodiscard]] constexpr Isize cols() const { return Cols; }

  Scalar& operator()(const Isize row, const Isize col = 0) { return this->data_[row + col * Rows]; }

  const Scalar& operator()(const Isize row, const Isize col = 0) const { return this->data_[row + col * Rows]; }

  template <int OtherRows, int OtherCols = 1>
  [[nodiscard]] View<Matrix<Scalar_, OtherRows, OtherCols>> slice(
      const Slice<OtherRows> row_slice = Slice<OtherRows>::all(),
      const Slice<OtherCols> col_slice = Slice<OtherCols>::all()) {
    return View<Matrix<Scalar_, OtherRows, OtherCols>>{this->data_ + row_slice.start_ + col_slice.start_ * Rows, Rows,
                                                       1};
  }

  template <int OtherRows, int OtherCols = 1>
  [[nodiscard]] View<const Matrix<Scalar_, OtherRows, OtherCols>> slice(
      const Slice<OtherRows> row_slice = Slice<OtherRows>::all(),
      const Slice<OtherCols> col_slice = Slice<OtherCols>::all()) const {
    return View<const Matrix<Scalar_, OtherRows, OtherCols>>{this->data_ + row_slice.start_ + col_slice.start_ * Rows,
                                                             Rows, 1};
  }
};

template <typename Scalar_, int Rows_>
using Vector = Matrix<Scalar_, Rows_, 1>;

template <typename T, int Rows_, int Cols_>
struct Array {
  using Scalar = ScalarOf<T>::Type;

  Scalar* data_{nullptr};

  // ~Array() { sycl::free(this->data_, queue); }

  void resize(const Isize size)
    requires(!HasScalar<T>)
  {
    if (size == 0) {
      this->data_ = nullptr;
      return;
    }
    this->data_ = sycl::malloc_device<Scalar>(static_cast<Usize>(size), queue);
  }

  void resize(const Isize size)
    requires(HasScalar<T>)
  {
    if (size == 0) {
      this->data_ = nullptr;
      return;
    }
    this->data_ = sycl::malloc_device<Scalar>(static_cast<Usize>(size * T::Rows * T::Cols), queue);
  }

  Scalar* data() { return this->data_; }

  [[nodiscard]] const Scalar* data() const { return this->data_; }

  Scalar& operator()(const Isize index)
    requires(!HasScalar<T>)
  {
    return this->data_[index];
  }

  const Scalar& operator()(const Isize index) const
    requires(!HasScalar<T>)
  {
    return this->data_[index];
  }

  [[nodiscard]] View<T> view(const Isize batch_index, const Isize batch_size)
    requires(HasScalar<T>)
  {
    return View<T>{this->data_ + batch_index, batch_size * T::Rows, batch_size};
  }

  [[nodiscard]] View<const T> view(const Isize batch_index, const Isize batch_size) const
    requires(HasScalar<T>)
  {
    return View<const T>{this->data_ + batch_index, batch_size * T::Rows, batch_size};
  }

  template <int OtherRows, int OtherCols = 1>
  [[nodiscard]] View<Matrix<Scalar, OtherRows, OtherCols>> slice(
      const Isize batch_index, const Isize batch_size, const Slice<OtherRows> row_slice = Slice<OtherRows>::all(),
      const Slice<OtherCols> col_slice = Slice<OtherCols>::all())
    requires(HasScalar<T>)
  {
    return View<Matrix<Scalar, OtherRows, OtherCols>>{
        this->data_ + batch_index + (row_slice.start_ + col_slice.start_ * T::Rows) * batch_size, batch_size * T::Rows,
        batch_size};
  }

  template <int OtherRows, int OtherCols = 1>
  [[nodiscard]] View<const Matrix<Scalar, OtherRows, OtherCols>> slice(
      const Isize batch_index, const Isize batch_size, const Slice<OtherRows> row_slice = Slice<OtherRows>::all(),
      const Slice<OtherCols> col_slice = Slice<OtherCols>::all()) const
    requires(HasScalar<T>)
  {
    return View<const Matrix<Scalar, OtherRows, OtherCols>>{
        this->data_ + batch_index + (row_slice.start_ + col_slice.start_ * T::Rows) * batch_size, batch_size * T::Rows,
        batch_size};
  }
};

template <int ElementBlock, int ThreadPerElement>
struct ElementWorkItem {
  const sycl::nd_item<1> item_;
  const Isize local_element_;
  const Isize local_thread_;
  const Isize element_index_;
  const bool valid_element_;

  ElementWorkItem(const sycl::nd_item<1> item, const Isize element_number)
      : item_(item),
        local_element_(static_cast<Isize>(item.get_local_id(0)) % ElementBlock),
        local_thread_(static_cast<Isize>(item.get_local_id(0)) / ElementBlock),
        element_index_(static_cast<Isize>(item.get_group_linear_id()) * ElementBlock + this->local_element_),
        valid_element_(this->element_index_ < element_number) {}

  [[nodiscard]] bool isValid() const { return this->valid_element_; }

  void barrier() const { sycl::group_barrier(this->item_.get_group()); }
};

template <int ElementBlock, int ThreadPerElement>
struct ElementWorkGroup {
  using WorkItem = ElementWorkItem<ElementBlock, ThreadPerElement>;
  static constexpr Isize kElementBlock = ElementBlock;
  static constexpr Isize kThreadPerElement = ThreadPerElement;
  static constexpr Isize kWorkGroupSize = ElementBlock * ThreadPerElement;

  [[nodiscard]] static consteval Isize getColumnsPerThread(const Isize basis_number) {
    return (basis_number + kThreadPerElement - 1) / kThreadPerElement;
  }

  [[nodiscard]] static sycl::nd_range<1> getNdRange(const Isize element_number) {
    const std::size_t group_count = static_cast<std::size_t>((element_number + kElementBlock - 1) / kElementBlock);
    return {sycl::range<1>{group_count * static_cast<std::size_t>(kWorkGroupSize)},
            sycl::range<1>{static_cast<std::size_t>(kWorkGroupSize)}};
  }
};

template <int BasisFunctionNumber, int SharedRows = 0, int SharedCols = BasisFunctionNumber>
consteval int getVolumeElementBlock() {
  if constexpr (SharedRows > 0 && BasisFunctionNumber <= 64 &&
                static_cast<Usize>(SharedRows * SharedCols * 8) * sizeof(Real) <= kSharedMemoryBudget) {
    return 8;
  } else {
    return 4;
  }
}

template <int BasisFunctionNumber, int SharedRows = 0, int SharedCols = BasisFunctionNumber>
using VolumeWorkGroup = ElementWorkGroup<getVolumeElementBlock<BasisFunctionNumber, SharedRows, SharedCols>(),
                                         (BasisFunctionNumber > 64) ? 64 : 32>;

template <int ConservedNumber, int Dimension, int Cols, int ElementBlock>
consteval int getGradientBatchSize() {
  constexpr Usize kRowBytes = static_cast<Usize>(Cols * ElementBlock) * sizeof(Real);
  if constexpr (static_cast<Usize>(ConservedNumber * Dimension) * kRowBytes <= kSharedMemoryBudget) {
    return ConservedNumber * Dimension;
  } else if constexpr (static_cast<Usize>(ConservedNumber) * kRowBytes <= kSharedMemoryBudget) {
    return ConservedNumber;
  } else if constexpr (static_cast<Usize>(Dimension) * kRowBytes <= kSharedMemoryBudget) {
    return Dimension;
  } else {
    return 1;
  }
}

template <int QuadratureNumber>
consteval int getAdjacencyElementBlock() {
  if constexpr (QuadratureNumber == 1) {
    return 64;
  } else if constexpr (QuadratureNumber <= 8) {
    return 8;
  } else {
    return 4;
  }
}

template <int QuadratureNumber>
consteval int getAdjacencyThreadPerElement() {
  if constexpr (QuadratureNumber == 1) {
    return 1;
  } else if constexpr (QuadratureNumber <= 8) {
    return 8;
  } else if constexpr (QuadratureNumber <= 16) {
    return 16;
  } else if constexpr (QuadratureNumber <= 32) {
    return 32;
  } else if constexpr (QuadratureNumber <= 64) {
    return 64;
  } else {
    return 128;
  }
}

template <int QuadratureNumber>
using AdjacencyWorkGroup =
    ElementWorkGroup<getAdjacencyElementBlock<QuadratureNumber>(), getAdjacencyThreadPerElement<QuadratureNumber>()>;

template <typename Scalar_, int BasisFunctionNumber, int BatchSize, int ElementBlock>
inline void multiplySharedResidualByMassInverse(
    const SharedMatrix<Scalar_, BatchSize, BasisFunctionNumber, ElementBlock>& shared_residual,
    const View<const Matrix<Scalar_, BasisFunctionNumber, BasisFunctionNumber>>& local_mass_matrix_inverse,
    const Isize basis_index, StaticVector<Scalar_, BatchSize>& result) {
  result.setZero();
  for (Isize row_index = 0; row_index < BasisFunctionNumber; row_index++) {
    const Scalar_ mass_inverse = local_mass_matrix_inverse(row_index, basis_index);
#pragma unroll
    for (Isize local_component = 0; local_component < BatchSize; local_component++) {
      result(local_component) += shared_residual(local_component, row_index) * mass_inverse;
    }
  }
}

// These two functions are example functions only, do not call them.

// BLAS Level 2

template <typename T, typename U, typename V, bool TransposeA = NoTranspose>
inline void gemv(const T& a, const U& b, V& c) {
  using Scalar = T::Scalar;
  constexpr Isize m = TransposeA ? a.cols() : a.rows();
  constexpr Isize n = TransposeA ? a.rows() : a.cols();
  for (Isize i = 0; i < m; i++) {
    Scalar sum = Scalar(0);
    for (Isize j = 0; j < n; j++) {
      const Scalar a_value = TransposeA ? a(j, i) : a(i, j);
      const Scalar b_value = b(j);
      sum += a_value * b_value;
    }
    c(i) = sum;
  }
}

// BLAS Level 3

template <typename T, typename U, typename V, bool TransposeA = NoTranspose, bool TransposeB = NoTranspose>
inline void gemm(const T& a, const U& b, V& c) {
  using Scalar = T::Scalar;
  constexpr Isize m = TransposeA ? a.cols() : a.rows();
  constexpr Isize k = TransposeA ? a.rows() : a.cols();
  constexpr Isize n = TransposeB ? b.cols() : b.rows();
  for (Isize i = 0; i < m; i++) {
    for (Isize j = 0; j < n; j++) {
      Scalar sum = Scalar(0);
      for (Isize p = 0; p < k; p++) {
        const Scalar a_value = TransposeA ? a(p, i) : a(i, p);
        const Scalar b_value = TransposeB ? b(j, p) : b(p, j);
        sum += a_value * b_value;
      }
      c(i, j) = sum;
    }
  }
}

// NOLINTEND(readability-identifier-naming)

}  // namespace SubrosaDG::Device

#endif  // SUBROSA_DG_MATRIX_DEVICE_CPP_
