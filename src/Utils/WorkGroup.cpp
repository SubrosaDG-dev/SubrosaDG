/**
 * @file WorkGroup.cpp
 * @brief The header file of SubrosaDG work group.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2026-12-05
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_WORK_GROUP_CPP_
#define SUBROSA_DG_WORK_GROUP_CPP_

#include <cstddef>
#include <sycl/sycl.hpp>

#include "Utils/BasicDataType.cpp"
#include "Utils/Constant.cpp"

namespace SubrosaDG::Device {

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

}  // namespace SubrosaDG::Device

#endif  // SUBROSA_DG_WORK_GROUP_CPP_
