/**
 * @file MatrixDevice.cpp
 * @brief The header file of SubrosaDG device matrix.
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
#include <utility>

#include "Cmake.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Constant.cpp"
#include "Utils/Enum.cpp"

namespace SubrosaDG::Device {

template <int Extent>
struct Slice {
  Isize start_{0};

  [[nodiscard]] static constexpr Slice all() { return Slice{.start_ = 0}; }

  [[nodiscard]] static constexpr Slice seqN(const Isize start) { return Slice{.start_ = start}; }

  [[nodiscard]] constexpr Isize index(const Isize offset) const { return this->start_ + offset; }
};

template <typename ScalarType, int RowCount, int ColCount = 1, LayoutEnum Layout = LayoutEnum::Strided>
struct MatrixView;

template <typename ScalarType, int RowCount, int ColCount>
struct MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Dense> {
  using Scalar = std::remove_const_t<ScalarType>;
  static constexpr int kRows = RowCount;
  static constexpr int kCols = ColCount;
  static constexpr LayoutEnum kLayout = LayoutEnum::Dense;
  static constexpr bool kIsConst = std::is_const_v<ScalarType>;

  ScalarType* data_{nullptr};

  constexpr MatrixView() = default;

  constexpr explicit MatrixView(ScalarType* data) noexcept : data_(data) {}

  // Allow mutable Dense -> const Dense implicit conversion.
  template <typename OtherScalar>
    requires(kIsConst && std::is_same_v<OtherScalar, Scalar>)
  constexpr MatrixView(const MatrixView<OtherScalar, RowCount, ColCount, LayoutEnum::Dense>& other) noexcept
      : data_(other.data_) {}

  [[nodiscard]] constexpr ScalarType* data() const { return this->data_; }

  [[nodiscard]] constexpr Isize rows() const { return kRows; }

  [[nodiscard]] constexpr Isize cols() const { return kCols; }

  [[nodiscard]] constexpr ScalarType& operator()(const Isize row, const Isize col = 0) const {
    return this->data_[row + col * kRows];
  }

  void setZero() const
    requires(!kIsConst)
  {
    for (Isize col = 0; col < kCols; col++) {
      for (Isize row = 0; row < kRows; row++) {
        (*this)(row, col) = Scalar(0);
      }
    }
  }

  [[nodiscard]] Scalar squaredNorm() const {
    Scalar result = Scalar(0);
    for (Isize col = 0; col < kCols; col++) {
      for (Isize row = 0; row < kRows; row++) {
        const Scalar value = (*this)(row, col);
        result += value * value;
      }
    }
    return result;
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] constexpr MatrixView<ScalarType, SliceRows, SliceCols,
                                     (SliceCols == 1 || SliceRows == kRows) ? LayoutEnum::Dense : LayoutEnum::Strided>
  slice(const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
        const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) const {
    static_assert(SliceRows <= kRows && SliceCols <= kCols, "Slice exceeds MatrixView dimensions.");
    if constexpr (SliceCols == 1 || SliceRows == kRows) {
      return MatrixView<ScalarType, SliceRows, SliceCols, LayoutEnum::Dense>{this->data_ + row_slice.start_ +
                                                                             col_slice.start_ * kRows};
    } else {
      return MatrixView<ScalarType, SliceRows, SliceCols, LayoutEnum::Strided>{
          this->data_ + row_slice.start_ + col_slice.start_ * kRows, kRows, 1};
    }
  }

  template <int NewRows, int NewCols = 1>
  [[nodiscard]] constexpr MatrixView<ScalarType, NewRows, NewCols, LayoutEnum::Dense> reshaped() const {
    static_assert(NewRows * NewCols == kRows * kCols, "Reshaped MatrixView must preserve element count.");
    return MatrixView<ScalarType, NewRows, NewCols, LayoutEnum::Dense>{this->data_};
  }
};

template <typename ScalarType, int RowCount, int ColCount>
struct MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Strided> {
  using Scalar = std::remove_const_t<ScalarType>;
  static constexpr int kRows = RowCount;
  static constexpr int kCols = ColCount;
  static constexpr LayoutEnum kLayout = LayoutEnum::Strided;
  static constexpr bool kIsConst = std::is_const_v<ScalarType>;

  ScalarType* data_{nullptr};
  Isize outer_stride_{kRows};
  Isize inner_stride_{1};

  constexpr MatrixView() = default;

  constexpr MatrixView(ScalarType* data, const Isize outer_stride, const Isize inner_stride) noexcept
      : data_(data), outer_stride_(outer_stride), inner_stride_(inner_stride) {}

  template <typename OtherScalar>
    requires(std::is_same_v<std::remove_const_t<OtherScalar>, Scalar> && (kIsConst || !std::is_const_v<OtherScalar>))
  constexpr MatrixView(const MatrixView<OtherScalar, RowCount, ColCount, LayoutEnum::Dense>& other) noexcept
      : data_(other.data_) {}

  template <typename OtherScalar>
    requires(kIsConst && std::is_same_v<OtherScalar, Scalar>)
  constexpr MatrixView(const MatrixView<OtherScalar, RowCount, ColCount, LayoutEnum::Strided>& other) noexcept
      : data_(other.data_), outer_stride_(other.outer_stride_), inner_stride_(other.inner_stride_) {}

  [[nodiscard]] constexpr ScalarType* data() const { return this->data_; }

  [[nodiscard]] constexpr Isize rows() const { return kRows; }

  [[nodiscard]] constexpr Isize cols() const { return kCols; }

  [[nodiscard]] constexpr ScalarType& operator()(const Isize row, const Isize col = 0) const {
    return this->data_[row * this->inner_stride_ + col * this->outer_stride_];
  }

  void setZero() const
    requires(!kIsConst)
  {
    for (Isize col = 0; col < kCols; col++) {
      for (Isize row = 0; row < kRows; row++) {
        (*this)(row, col) = Scalar(0);
      }
    }
  }

  [[nodiscard]] Scalar squaredNorm() const {
    Scalar result = Scalar(0);
    for (Isize col = 0; col < kCols; col++) {
      for (Isize row = 0; row < kRows; row++) {
        const Scalar value = (*this)(row, col);
        result += value * value;
      }
    }
    return result;
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] constexpr MatrixView<ScalarType, SliceRows, SliceCols, LayoutEnum::Strided> slice(
      const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
      const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) const {
    static_assert(SliceRows <= kRows && SliceCols <= kCols, "Slice exceeds MatrixView dimensions.");
    return MatrixView<ScalarType, SliceRows, SliceCols, LayoutEnum::Strided>{
        this->data_ + row_slice.start_ * this->inner_stride_ + col_slice.start_ * this->outer_stride_,
        this->outer_stride_, this->inner_stride_};
  }

  template <int NewRows, int NewCols = 1>
  [[nodiscard]] constexpr MatrixView<ScalarType, NewRows, NewCols, LayoutEnum::Strided> reshaped() const {
    static_assert(kCols == 1, "Strided reshape requires a 1D vector view.");
    static_assert(NewRows * NewCols == kRows, "Reshaped MatrixView must preserve element count.");
    return MatrixView<ScalarType, NewRows, NewCols, LayoutEnum::Strided>{this->data_, this->inner_stride_ * NewRows,
                                                                         this->inner_stride_};
  }
};

template <typename ScalarType, int RowCount, LayoutEnum Layout = LayoutEnum::Strided>
using VectorView = MatrixView<ScalarType, RowCount, 1, Layout>;

template <typename ScalarType, int RowCount, int ColCount>
using DenseMatrixView = MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Dense>;

template <typename ScalarType, int RowCount>
using DenseVectorView = VectorView<ScalarType, RowCount, LayoutEnum::Dense>;

template <typename ScalarType, int RowCount, int ColCount, LayoutEnum Layout>
const sycl::stream& operator<<(const sycl::stream& sout,
                               const MatrixView<ScalarType, RowCount, ColCount, Layout>& view) {
  for (Isize row = 0; row < view.rows(); row++) {
    for (Isize col = 0; col < view.cols(); col++) {
      sout << view(row, col) << " ";
    }
    sout << sycl::endl;
  }
  return sout;
}

template <typename ScalarType, int RowCount = 0, int ColCount = 1>
struct ArrayView {
  using Scalar = std::remove_const_t<ScalarType>;
  static constexpr int kRows = RowCount;
  static constexpr int kCols = ColCount;
  static constexpr bool kIsScalar = (RowCount == 0);
  static constexpr bool kIsConst = std::is_const_v<ScalarType>;

  ScalarType* data_{nullptr};

  constexpr ArrayView() = default;

  constexpr explicit ArrayView(ScalarType* data) noexcept : data_(data) {}

  template <typename OtherScalar>
    requires(kIsConst && std::is_same_v<OtherScalar, Scalar>)
  constexpr ArrayView(const ArrayView<OtherScalar, RowCount, ColCount>& other) noexcept : data_(other.data_) {}

  [[nodiscard]] constexpr ScalarType* data() const { return this->data_; }

  [[nodiscard]] constexpr ScalarType& operator()(const Isize index) const
    requires kIsScalar
  {
    return this->data_[index];
  }

  [[nodiscard]] constexpr MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Strided> view(
      const Isize batch_index, const Isize batch_size) const
    requires(!kIsScalar)
  {
    return MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Strided>{this->data_ + batch_index,
                                                                           batch_size * kRows, batch_size};
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] constexpr MatrixView<ScalarType, SliceRows, SliceCols, LayoutEnum::Strided> slice(
      const Isize batch_index, const Isize batch_size, const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
      const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) const
    requires(!kIsScalar)
  {
    static_assert(SliceRows <= kRows && SliceCols <= kCols, "Slice exceeds ArrayView matrix dimensions.");
    return MatrixView<ScalarType, SliceRows, SliceCols, LayoutEnum::Strided>{
        this->data_ + batch_index + (row_slice.start_ + col_slice.start_ * kRows) * batch_size, batch_size * kRows,
        batch_size};
  }
};

template <typename ScalarType, int RowCount, int ColCount>
struct StaticMatrix {
  static_assert(!std::is_const_v<ScalarType>, "StaticMatrix scalar type must be non-const.");
  static_assert(RowCount > 0 && ColCount > 0, "StaticMatrix dimensions must be positive.");

  using Scalar = ScalarType;
  static constexpr int kRows = RowCount;
  static constexpr int kCols = ColCount;

  ScalarType data_[RowCount * ColCount];

  [[nodiscard]] constexpr ScalarType* data() { return this->data_; }

  [[nodiscard]] constexpr const ScalarType* data() const { return this->data_; }

  [[nodiscard]] constexpr Isize rows() const { return kRows; }

  [[nodiscard]] constexpr Isize cols() const { return kCols; }

  [[nodiscard]] constexpr ScalarType& operator()(const Isize row, const Isize col = 0) {
    return this->data_[row + col * kRows];
  }

  [[nodiscard]] constexpr const ScalarType& operator()(const Isize row, const Isize col = 0) const {
    return this->data_[row + col * kRows];
  }

  void setZero() {
    for (Isize col = 0; col < kCols; col++) {
      for (Isize row = 0; row < kRows; row++) {
        (*this)(row, col) = ScalarType(0);
      }
    }
  }

  [[nodiscard]] ScalarType squaredNorm() const {
    ScalarType result = ScalarType(0);
    for (Isize col = 0; col < kCols; col++) {
      for (Isize row = 0; row < kRows; row++) {
        const ScalarType value = (*this)(row, col);
        result += value * value;
      }
    }
    return result;
  }

  [[nodiscard]] constexpr MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Dense> view() {
    return MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Dense>{this->data_};
  }

  [[nodiscard]] constexpr MatrixView<const ScalarType, RowCount, ColCount, LayoutEnum::Dense> view() const {
    return MatrixView<const ScalarType, RowCount, ColCount, LayoutEnum::Dense>{this->data_};
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] constexpr MatrixView<ScalarType, SliceRows, SliceCols,
                                     (SliceCols == 1 || SliceRows == kRows) ? LayoutEnum::Dense : LayoutEnum::Strided>
  slice(const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
        const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) {
    return this->view().template slice<SliceRows, SliceCols>(row_slice, col_slice);
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] constexpr MatrixView<const ScalarType, SliceRows, SliceCols,
                                     (SliceCols == 1 || SliceRows == kRows) ? LayoutEnum::Dense : LayoutEnum::Strided>
  slice(const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
        const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) const {
    return this->view().template slice<SliceRows, SliceCols>(row_slice, col_slice);
  }
};

template <typename ScalarType, int RowCount>
using StaticVector = StaticMatrix<ScalarType, RowCount, 1>;

template <typename ScalarType, int RowCount, int ColCount>
const sycl::stream& operator<<(const sycl::stream& sout, const StaticMatrix<ScalarType, RowCount, ColCount>& matrix) {
  return sout << matrix.view();
}

template <typename ScalarType, int RowCount, int ColCount, int ElementBlock>
struct SharedMatrix {
  using Scalar = ScalarType;
  static constexpr int kRows = RowCount;
  static constexpr int kCols = ColCount;
  static constexpr Isize kElementBlock = ElementBlock;
  static constexpr Usize kBufferSize = static_cast<Usize>(kRows * kCols * kElementBlock);
  static constexpr Usize kBufferBytes = kBufferSize * sizeof(ScalarType);

  const sycl::local_accessor<ScalarType, 1>& buffer_;
  const Isize local_element_;

  SharedMatrix(const sycl::local_accessor<ScalarType, 1>& buffer, const Isize local_element)
      : buffer_(buffer), local_element_(local_element) {
    static_assert(kBufferBytes <= kDeviceMaxSharedMemoryBytes,
                  "SharedMatrix buffer exceeds kDeviceMaxSharedMemoryBytes.");
  }

  [[nodiscard]] constexpr Isize rows() const { return kRows; }

  [[nodiscard]] constexpr Isize cols() const { return kCols; }

  [[nodiscard]] ScalarType& operator()(const Isize row, const Isize col) {
    return this->buffer_[static_cast<Usize>((row * kCols + col) * kElementBlock + this->local_element_)];
  }

  [[nodiscard]] const ScalarType& operator()(const Isize row, const Isize col) const {
    return this->buffer_[static_cast<Usize>((row * kCols + col) * kElementBlock + this->local_element_)];
  }
};

template <typename ScalarType>
struct UsmBuffer {
  using Scalar = ScalarType;

  ScalarType* data_{nullptr};
  Usize count_{0};

  UsmBuffer() = default;

  UsmBuffer(const UsmBuffer&) = delete;

  UsmBuffer& operator=(const UsmBuffer&) = delete;

  UsmBuffer(UsmBuffer&& other) noexcept
      : data_(std::exchange(other.data_, nullptr)), count_(std::exchange(other.count_, 0)) {}

  UsmBuffer& operator=(UsmBuffer&& other) noexcept {
    if (this != &other) {
      this->reset();
      this->data_ = std::exchange(other.data_, nullptr);
      this->count_ = std::exchange(other.count_, 0);
    }
    return *this;
  }

  ~UsmBuffer() noexcept {
    try {
      this->reset();
    } catch (...) {
    }
  }

  void allocate(const Usize count) {
    if (count == this->count_) {
      return;
    }
    this->reset();
    if (count > 0) {
      this->data_ = sycl::malloc_device<ScalarType>(count, queue);
      this->count_ = count;
    }
  }

  void reset() {
    if (this->data_ != nullptr) {
      queue.wait();
      sycl::free(this->data_, queue);
      this->data_ = nullptr;
      this->count_ = 0;
    }
  }

  [[nodiscard]] ScalarType* data() { return this->data_; }

  [[nodiscard]] const ScalarType* data() const { return this->data_; }

  [[nodiscard]] Usize count() const { return this->count_; }

  [[nodiscard]] bool empty() const { return this->count_ == 0; }
};

template <typename ScalarType, int RowCount, int ColCount>
struct Matrix {
  using Scalar = ScalarType;
  static constexpr int kRows = RowCount;
  static constexpr int kCols = ColCount;

  UsmBuffer<ScalarType> buffer_;

  Matrix() = default;

  Matrix(const Matrix&) = delete;

  Matrix& operator=(const Matrix&) = delete;

  Matrix(Matrix&&) noexcept = default;

  Matrix& operator=(Matrix&&) noexcept = default;

  ~Matrix() = default;

  void allocate() { this->buffer_.allocate(static_cast<Usize>(kRows * kCols)); }

  void reset() { this->buffer_.reset(); }

  [[nodiscard]] bool empty() const { return this->buffer_.empty(); }

  [[nodiscard]] static constexpr Usize byteSize() { return static_cast<Usize>(kRows * kCols * sizeof(ScalarType)); }

  [[nodiscard]] ScalarType* data() { return this->buffer_.data(); }

  [[nodiscard]] const ScalarType* data() const { return this->buffer_.data(); }

  [[nodiscard]] constexpr Isize rows() const { return kRows; }

  [[nodiscard]] constexpr Isize cols() const { return kCols; }

  [[nodiscard]] MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Dense> view() {
    return MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::Dense>{this->buffer_.data()};
  }

  [[nodiscard]] MatrixView<const ScalarType, RowCount, ColCount, LayoutEnum::Dense> view() const {
    return MatrixView<const ScalarType, RowCount, ColCount, LayoutEnum::Dense>{this->buffer_.data()};
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] MatrixView<ScalarType, SliceRows, SliceCols,
                           (SliceCols == 1 || SliceRows == kRows) ? LayoutEnum::Dense : LayoutEnum::Strided>
  slice(const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
        const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) {
    return this->view().template slice<SliceRows, SliceCols>(row_slice, col_slice);
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] MatrixView<const ScalarType, SliceRows, SliceCols,
                           (SliceCols == 1 || SliceRows == kRows) ? LayoutEnum::Dense : LayoutEnum::Strided>
  slice(const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
        const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) const {
    return this->view().template slice<SliceRows, SliceCols>(row_slice, col_slice);
  }
};

template <typename ScalarType, int RowCount>
using Vector = Matrix<ScalarType, RowCount, 1>;

template <typename ScalarType, int RowCount = 0, int ColCount = 1>
struct Array {
  using Scalar = ScalarType;
  static constexpr int kRows = RowCount;
  static constexpr int kCols = ColCount;
  static constexpr bool kIsScalar = (RowCount == 0);

  UsmBuffer<ScalarType> buffer_;
  Isize size_{0};

  Array() = default;

  Array(const Array&) = delete;

  Array& operator=(const Array&) = delete;

  Array(Array&& other) noexcept : buffer_(std::move(other.buffer_)), size_(std::exchange(other.size_, 0)) {}

  Array& operator=(Array&& other) noexcept {
    if (this != &other) {
      this->buffer_ = std::move(other.buffer_);
      this->size_ = std::exchange(other.size_, 0);
    }
    return *this;
  }

  ~Array() = default;

  void resize(const Isize size) {
    this->size_ = (size > 0) ? size : 0;
    const Usize element_count =
        kIsScalar ? static_cast<Usize>(this->size_)
                  : static_cast<Usize>(this->size_) * static_cast<Usize>(kRows) * static_cast<Usize>(kCols);
    this->buffer_.allocate(element_count);
  }

  void reset() {
    this->buffer_.reset();
    this->size_ = 0;
  }

  [[nodiscard]] Isize size() const { return this->size_; }

  [[nodiscard]] bool empty() const { return this->size_ == 0; }

  [[nodiscard]] Usize byteSize() const { return this->buffer_.count() * sizeof(ScalarType); }

  [[nodiscard]] ScalarType* data() { return this->buffer_.data(); }

  [[nodiscard]] const ScalarType* data() const { return this->buffer_.data(); }

  [[nodiscard]] ArrayView<ScalarType, RowCount, ColCount> view() {
    return ArrayView<ScalarType, RowCount, ColCount>{this->buffer_.data()};
  }

  [[nodiscard]] ArrayView<const ScalarType, RowCount, ColCount> view() const {
    return ArrayView<const ScalarType, RowCount, ColCount>{this->buffer_.data()};
  }
};

}  // namespace SubrosaDG::Device

#endif  // SUBROSA_DG_MATRIX_DEVICE_CPP_
