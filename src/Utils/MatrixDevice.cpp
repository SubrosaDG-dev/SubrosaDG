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

#include <array>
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

inline constexpr int kAoSoABlockSize{4};

template <typename ScalarType, int RowCount, int ColCount = 1, LayoutEnum Layout = LayoutEnum::BlockedSoA>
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
struct MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::BlockedSoA> {
  using Scalar = std::remove_const_t<ScalarType>;
  static constexpr int kRows = RowCount;
  static constexpr int kCols = ColCount;
  static constexpr Isize kInnerStride = kAoSoABlockSize;
  static constexpr Isize kOuterStride = kRows * kAoSoABlockSize;
  static constexpr LayoutEnum kLayout = LayoutEnum::BlockedSoA;
  static constexpr bool kIsConst = std::is_const_v<ScalarType>;

  ScalarType* data_{nullptr};

  constexpr MatrixView() = default;

  constexpr explicit MatrixView(ScalarType* data) noexcept : data_(data) {}

  // Allow mutable BlockedSoA -> const BlockedSoA implicit conversion.
  template <typename OtherScalar>
    requires(kIsConst && std::is_same_v<OtherScalar, Scalar>)
  constexpr MatrixView(const MatrixView<OtherScalar, RowCount, ColCount, LayoutEnum::BlockedSoA>& other) noexcept
      : data_(other.data_) {}

  [[nodiscard]] constexpr ScalarType* data() const { return this->data_; }

  [[nodiscard]] constexpr Isize rows() const { return kRows; }

  [[nodiscard]] constexpr Isize cols() const { return kCols; }

  [[nodiscard]] constexpr ScalarType& operator()(const Isize row, const Isize col = 0) const {
    return this->data_[(row + col * kRows) * kAoSoABlockSize];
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
                                     (SliceCols == 1 || SliceRows == kRows) ? LayoutEnum::BlockedSoA
                                                                            : LayoutEnum::Strided>
  slice(const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
        const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) const {
    static_assert(SliceRows <= kRows && SliceCols <= kCols, "Slice exceeds MatrixView dimensions.");
    ScalarType* sliced_data = this->data_ + (row_slice.start_ + col_slice.start_ * kRows) * kAoSoABlockSize;
    if constexpr (SliceCols == 1 || SliceRows == kRows) {
      return MatrixView<ScalarType, SliceRows, SliceCols, LayoutEnum::BlockedSoA>{sliced_data};
    } else {
      return MatrixView<ScalarType, SliceRows, SliceCols, LayoutEnum::Strided>{sliced_data, kOuterStride, kInnerStride};
    }
  }

  template <int NewRows, int NewCols = 1>
  [[nodiscard]] constexpr MatrixView<ScalarType, NewRows, NewCols, LayoutEnum::BlockedSoA> reshaped() const {
    static_assert(NewRows * NewCols == kRows * kCols, "Reshaped MatrixView must preserve element count.");
    return MatrixView<ScalarType, NewRows, NewCols, LayoutEnum::BlockedSoA>{this->data_};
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
    requires(std::is_same_v<std::remove_const_t<OtherScalar>, Scalar> && (kIsConst || !std::is_const_v<OtherScalar>))
  constexpr MatrixView(const MatrixView<OtherScalar, RowCount, ColCount, LayoutEnum::BlockedSoA>& other) noexcept
      : data_(other.data_), outer_stride_(kRows * kAoSoABlockSize), inner_stride_(kAoSoABlockSize) {}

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

template <typename ScalarType, int RowCount, LayoutEnum Layout = LayoutEnum::BlockedSoA>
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

  [[nodiscard]] constexpr ScalarType* elementData(const Isize batch_index) const
    requires(!kIsScalar)
  {
    constexpr std::size_t kBlockStride =
        static_cast<std::size_t>(kAoSoABlockSize) * static_cast<std::size_t>(kRows) * static_cast<std::size_t>(kCols);
    const Usize unsigned_index = static_cast<Usize>(batch_index);
    const Usize block = unsigned_index / static_cast<Usize>(kAoSoABlockSize);
    const Usize lane = unsigned_index % static_cast<Usize>(kAoSoABlockSize);
    return this->data_ + static_cast<std::size_t>(block) * kBlockStride + static_cast<std::size_t>(lane);
  }

  [[nodiscard]] constexpr MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::BlockedSoA> view(
      const Isize batch_index) const
    requires(!kIsScalar)
  {
    return MatrixView<ScalarType, RowCount, ColCount, LayoutEnum::BlockedSoA>{this->elementData(batch_index)};
  }

  template <int SliceRows, int SliceCols = 1>
  [[nodiscard]] constexpr MatrixView<ScalarType, SliceRows, SliceCols,
                                     (SliceCols == 1 || SliceRows == kRows) ? LayoutEnum::BlockedSoA
                                                                            : LayoutEnum::Strided>
  slice(const Isize batch_index, const Slice<SliceRows> row_slice = Slice<SliceRows>::all(),
        const Slice<SliceCols> col_slice = Slice<SliceCols>::all()) const
    requires(!kIsScalar)
  {
    return this->view(batch_index).template slice<SliceRows, SliceCols>(row_slice, col_slice);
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
  std::size_t count_{0};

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

  void allocate(const std::size_t count) {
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

  [[nodiscard]] std::size_t count() const { return this->count_; }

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

  void allocate() { this->buffer_.allocate(static_cast<std::size_t>(kRows) * static_cast<std::size_t>(kCols)); }

  void reset() { this->buffer_.reset(); }

  [[nodiscard]] bool empty() const { return this->buffer_.empty(); }

  [[nodiscard]] static constexpr std::size_t byteSize() {
    return static_cast<std::size_t>(kRows) * static_cast<std::size_t>(kCols) * sizeof(ScalarType);
  }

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
    if constexpr (kIsScalar) {
      this->buffer_.allocate(static_cast<std::size_t>(this->size_));
    } else {
      const std::size_t padded_size =
          ((static_cast<std::size_t>(this->size_) + static_cast<std::size_t>(kAoSoABlockSize - 1)) /
           static_cast<std::size_t>(kAoSoABlockSize)) *
          static_cast<std::size_t>(kAoSoABlockSize);
      const std::size_t element_count = padded_size * static_cast<std::size_t>(kRows) * static_cast<std::size_t>(kCols);
      this->buffer_.allocate(element_count);
    }
  }

  void reset() {
    this->buffer_.reset();
    this->size_ = 0;
  }

  [[nodiscard]] Isize size() const { return this->size_; }

  [[nodiscard]] bool empty() const { return this->size_ == 0; }

  [[nodiscard]] std::size_t allocatedCount() const { return this->buffer_.count(); }

  [[nodiscard]] std::size_t byteSize() const { return this->buffer_.count() * sizeof(ScalarType); }

  [[nodiscard]] ScalarType* data() { return this->buffer_.data(); }

  [[nodiscard]] const ScalarType* data() const { return this->buffer_.data(); }

  [[nodiscard]] ArrayView<ScalarType, RowCount, ColCount> view() {
    return ArrayView<ScalarType, RowCount, ColCount>{this->buffer_.data()};
  }

  [[nodiscard]] ArrayView<const ScalarType, RowCount, ColCount> view() const {
    return ArrayView<const ScalarType, RowCount, ColCount>{this->buffer_.data()};
  }
};

inline constexpr int kFaceSectorBytes{32};

template <typename ScalarType>
[[nodiscard]] consteval int getFaceSectorScalars() {
  return (kFaceSectorBytes > static_cast<int>(sizeof(ScalarType)))
             ? (kFaceSectorBytes / static_cast<int>(sizeof(ScalarType)))
             : 1;
}

template <typename ScalarType>
[[nodiscard]] consteval int alignFaceScalarCount(const int count) {
  constexpr int kSectorScalars = getFaceSectorScalars<ScalarType>();
  return ((count + kSectorScalars - 1) / kSectorScalars) * kSectorScalars;
}

template <typename ScalarType, typename VolumeElementTrait, int ComponentCount>
struct FaceContiguousLayout {
  static_assert(ComponentCount > 0, "FaceContiguousLayout ComponentCount must be positive.");

  static constexpr int kAdjacencyNumber = VolumeElementTrait::kAdjacencyNumber;
  static constexpr std::array<int, kAdjacencyNumber> kPerAdjacencyQuadratureNumber =
      VolumeElementTrait::kPerAdjacencyQuadratureNumber;

  [[nodiscard]] static consteval bool computeHasUniformFaces() {
    for (int face = 1; face < kAdjacencyNumber; face++) {
      if (kPerAdjacencyQuadratureNumber[static_cast<Usize>(face)] != kPerAdjacencyQuadratureNumber[0]) {
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] static consteval std::array<int, kAdjacencyNumber> computePerFacePaddedScalarCount() {
    std::array<int, kAdjacencyNumber> counts{};
    for (int face = 0; face < kAdjacencyNumber; face++) {
      counts[static_cast<Usize>(face)] =
          alignFaceScalarCount<ScalarType>(ComponentCount * kPerAdjacencyQuadratureNumber[static_cast<Usize>(face)]);
    }
    return counts;
  }

  [[nodiscard]] static consteval std::array<int, kAdjacencyNumber + 1> computeFaceOffset() {
    constexpr std::array<int, kAdjacencyNumber> kPaddedCounts = computePerFacePaddedScalarCount();
    std::array<int, kAdjacencyNumber + 1> offsets{};
    offsets[0] = 0;
    for (int face = 0; face < kAdjacencyNumber; face++) {
      offsets[static_cast<Usize>(face + 1)] =
          offsets[static_cast<Usize>(face)] + kPaddedCounts[static_cast<Usize>(face)];
    }
    return offsets;
  }

  static constexpr bool kHasUniformFaces = computeHasUniformFaces();
  static constexpr std::array<int, kAdjacencyNumber> kPerFacePaddedScalarCount = computePerFacePaddedScalarCount();
  static constexpr std::array<int, kAdjacencyNumber + 1> kFaceOffset = computeFaceOffset();
  static constexpr int kElementStride = kFaceOffset[static_cast<Usize>(kAdjacencyNumber)];

  [[nodiscard]] static constexpr std::size_t getFaceOffset(const Isize face_index) {
    if constexpr (kHasUniformFaces) {
      return static_cast<std::size_t>(face_index) * static_cast<std::size_t>(kPerFacePaddedScalarCount[0]);
    } else {
      return static_cast<std::size_t>(kFaceOffset[static_cast<Usize>(face_index)]);
    }
  }

  [[nodiscard]] static constexpr Isize getFaceQuadratureNumber(const Isize face_index) {
    if constexpr (kHasUniformFaces) {
      return kPerAdjacencyQuadratureNumber[0];
    } else {
      return kPerAdjacencyQuadratureNumber[static_cast<Usize>(face_index)];
    }
  }
};

// Row-major (component, q_local) view over one 32-byte sector-aligned face block.
// QuadratureNumber > 0 is a single-pointer compile-time stride view; QuadratureNumber == 0 carries runtime col count.
template <typename ScalarType, int ComponentCount, int QuadratureNumber = 0>
struct FaceMatrixView {
  static_assert(ComponentCount > 0 && QuadratureNumber > 0, "FaceMatrixView dimensions must be positive.");

  using Scalar = std::remove_const_t<ScalarType>;
  static constexpr int kRows = ComponentCount;
  static constexpr int kCols = QuadratureNumber;
  static constexpr int kRawScalarCount = ComponentCount * QuadratureNumber;
  static constexpr int kPaddedScalarCount = alignFaceScalarCount<Scalar>(kRawScalarCount);
  static constexpr int kPadScalarCount = kPaddedScalarCount - kRawScalarCount;
  static constexpr bool kIsConst = std::is_const_v<ScalarType>;

  ScalarType* data_{nullptr};

  constexpr FaceMatrixView() = default;

  constexpr explicit FaceMatrixView(ScalarType* data) noexcept : data_(data) {}

  template <typename OtherScalar>
    requires(kIsConst && std::is_same_v<OtherScalar, Scalar>)
  constexpr FaceMatrixView(const FaceMatrixView<OtherScalar, ComponentCount, QuadratureNumber>& other) noexcept
      : data_(other.data_) {}

  [[nodiscard]] constexpr ScalarType* data() const { return this->data_; }

  [[nodiscard]] constexpr Isize rows() const { return kRows; }

  [[nodiscard]] constexpr Isize cols() const { return kCols; }

  [[nodiscard]] constexpr ScalarType& operator()(const Isize row, const Isize col) const {
    return this->data_[row * kCols + col];
  }

  // Write one quadrature column and zero trailing sector-alignment scalars so every 32-byte sector is written in full.
  void storeQuadrature(const Isize col, const StaticVector<Scalar, ComponentCount>& values) const
    requires(!kIsConst)
  {
    for (Isize row = 0; row < kRows; row++) {
      (*this)(row, col) = values(row);
    }
    if constexpr (kPadScalarCount > 0) {
      for (Isize pad = col; pad < kPadScalarCount; pad += kCols) {
        this->data_[kRawScalarCount + pad] = Scalar(0);
      }
    }
  }

  void storeNegatedQuadrature(const Isize col, const StaticVector<Scalar, ComponentCount>& values) const
    requires(!kIsConst)
  {
    for (Isize row = 0; row < kRows; row++) {
      (*this)(row, col) = -values(row);
    }
    if constexpr (kPadScalarCount > 0) {
      for (Isize pad = col; pad < kPadScalarCount; pad += kCols) {
        this->data_[kRawScalarCount + pad] = Scalar(0);
      }
    }
  }

  void zeroAllPadding() const
    requires(!kIsConst)
  {
    if constexpr (kPadScalarCount > 0) {
      for (Isize pad = 0; pad < kPadScalarCount; pad++) {
        this->data_[kRawScalarCount + pad] = Scalar(0);
      }
    }
  }
};

template <typename ScalarType, int ComponentCount>
struct FaceMatrixView<ScalarType, ComponentCount, 0> {
  static_assert(ComponentCount > 0, "FaceMatrixView ComponentCount must be positive.");

  using Scalar = std::remove_const_t<ScalarType>;
  static constexpr int kRows = ComponentCount;
  static constexpr bool kIsConst = std::is_const_v<ScalarType>;

  ScalarType* data_{nullptr};
  Isize cols_{0};

  constexpr FaceMatrixView() = default;

  constexpr FaceMatrixView(ScalarType* data, const Isize cols) noexcept : data_(data), cols_(cols) {}

  template <typename OtherScalar>
    requires(kIsConst && std::is_same_v<OtherScalar, Scalar>)
  constexpr FaceMatrixView(const FaceMatrixView<OtherScalar, ComponentCount, 0>& other) noexcept
      : data_(other.data_), cols_(other.cols_) {}

  template <typename OtherScalar, int QuadratureNumber>
    requires(QuadratureNumber > 0 && std::is_same_v<std::remove_const_t<OtherScalar>, Scalar> &&
             (kIsConst || !std::is_const_v<OtherScalar>))
  constexpr FaceMatrixView(const FaceMatrixView<OtherScalar, ComponentCount, QuadratureNumber>& other) noexcept
      : data_(other.data_), cols_(QuadratureNumber) {}

  [[nodiscard]] constexpr ScalarType* data() const { return this->data_; }

  [[nodiscard]] constexpr Isize rows() const { return kRows; }

  [[nodiscard]] constexpr Isize cols() const { return this->cols_; }

  [[nodiscard]] constexpr ScalarType& operator()(const Isize row, const Isize col) const {
    return this->data_[row * this->cols_ + col];
  }
};

template <typename ScalarType, typename VolumeElementTrait, int ComponentCount>
struct FaceContiguousArrayView {
  using Scalar = std::remove_const_t<ScalarType>;
  using Layout = FaceContiguousLayout<Scalar, VolumeElementTrait, ComponentCount>;
  static constexpr bool kIsConst = std::is_const_v<ScalarType>;

  ScalarType* data_{nullptr};

  constexpr FaceContiguousArrayView() = default;

  constexpr explicit FaceContiguousArrayView(ScalarType* data) noexcept : data_(data) {}

  template <typename OtherScalar>
    requires(kIsConst && std::is_same_v<OtherScalar, Scalar>)
  constexpr FaceContiguousArrayView(
      const FaceContiguousArrayView<OtherScalar, VolumeElementTrait, ComponentCount>& other) noexcept
      : data_(other.data_) {}

  [[nodiscard]] constexpr ScalarType* data() const { return this->data_; }

  [[nodiscard]] constexpr ScalarType* faceData(const Isize element_index, const Isize face_index) const {
    return this->data_ + static_cast<std::size_t>(element_index) * static_cast<std::size_t>(Layout::kElementStride) +
           Layout::getFaceOffset(face_index);
  }

  template <int QuadratureNumber>
  [[nodiscard]] constexpr FaceMatrixView<ScalarType, ComponentCount, QuadratureNumber> face(
      const Isize element_index, const Isize face_index) const {
    return FaceMatrixView<ScalarType, ComponentCount, QuadratureNumber>{this->faceData(element_index, face_index)};
  }

  [[nodiscard]] constexpr FaceMatrixView<ScalarType, ComponentCount> face(const Isize element_index,
                                                                          const Isize face_index) const {
    return FaceMatrixView<ScalarType, ComponentCount>{this->faceData(element_index, face_index),
                                                      Layout::getFaceQuadratureNumber(face_index)};
  }
};

template <typename ScalarType, typename VolumeElementTrait, int ComponentCount>
struct FaceContiguousArray {
  using Scalar = ScalarType;
  using Layout = FaceContiguousLayout<ScalarType, VolumeElementTrait, ComponentCount>;

  UsmBuffer<ScalarType> buffer_;
  Isize size_{0};

  FaceContiguousArray() = default;

  FaceContiguousArray(const FaceContiguousArray&) = delete;

  FaceContiguousArray& operator=(const FaceContiguousArray&) = delete;

  FaceContiguousArray(FaceContiguousArray&& other) noexcept
      : buffer_(std::move(other.buffer_)), size_(std::exchange(other.size_, 0)) {}

  FaceContiguousArray& operator=(FaceContiguousArray&& other) noexcept {
    if (this != &other) {
      this->buffer_ = std::move(other.buffer_);
      this->size_ = std::exchange(other.size_, 0);
    }
    return *this;
  }

  ~FaceContiguousArray() = default;

  void resize(const Isize size) {
    this->size_ = (size > 0) ? size : 0;
    const std::size_t element_count =
        static_cast<std::size_t>(this->size_) * static_cast<std::size_t>(Layout::kElementStride);
    this->buffer_.allocate(element_count);
  }

  void reset() {
    this->buffer_.reset();
    this->size_ = 0;
  }

  [[nodiscard]] Isize size() const { return this->size_; }

  [[nodiscard]] bool empty() const { return this->size_ == 0; }

  [[nodiscard]] std::size_t byteSize() const { return this->buffer_.count() * sizeof(ScalarType); }

  [[nodiscard]] ScalarType* data() { return this->buffer_.data(); }

  [[nodiscard]] const ScalarType* data() const { return this->buffer_.data(); }

  [[nodiscard]] FaceContiguousArrayView<ScalarType, VolumeElementTrait, ComponentCount> view() {
    return FaceContiguousArrayView<ScalarType, VolumeElementTrait, ComponentCount>{this->buffer_.data()};
  }

  [[nodiscard]] FaceContiguousArrayView<const ScalarType, VolumeElementTrait, ComponentCount> view() const {
    return FaceContiguousArrayView<const ScalarType, VolumeElementTrait, ComponentCount>{this->buffer_.data()};
  }
};

}  // namespace SubrosaDG::Device

#endif  // SUBROSA_DG_MATRIX_DEVICE_CPP_
