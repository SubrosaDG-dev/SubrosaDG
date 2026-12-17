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

#include "Cmake.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/MatrixDevice.cpp"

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
    const auto group_count = static_cast<std::size_t>((element_number + kElementBlock - 1) / kElementBlock);
    return {sycl::range<1>{group_count * static_cast<std::size_t>(kWorkGroupSize)},
            sycl::range<1>{static_cast<std::size_t>(kWorkGroupSize)}};
  }
};

// NOLINTBEGIN(readability-identifier-naming)
inline constexpr Usize KiB{1024};
// NOLINTEND(readability-identifier-naming)
inline constexpr Usize kElementBlockSharedMemoryBudget{32 * KiB};

// Keep P3 element blocking at 32 KiB while letting high-SMEM GPUs use wider gradient batches for fused BR2 and P4/P5
// (136 KiB covers A100 P4 Hexahedron fused BR2: 15 * (2 * 125 + 25) * 4 * 8 = 132,000 bytes;
//  96 KiB covers sm_89 P3/P5 Hexahedron fused BR2: 69,120 / 74,880 bytes).
consteval Usize getGradientBatchSharedMemoryBudget() {
#if defined(SUBROSA_DG_GPU) && !defined(SUBROSA_DG_DEVELOP)
  if constexpr (kDeviceMaxSharedMemoryBytes >= 136 * KiB) {
    return 136 * KiB;
  } else if constexpr (kDeviceMaxSharedMemoryBytes >= 96 * KiB) {
    return 96 * KiB;
  } else if constexpr (kDeviceMaxSharedMemoryBytes >= 64 * KiB) {
    return 64 * KiB;
  } else {
    return 32 * KiB;
  }
#else   // defined(SUBROSA_DG_GPU) && !defined(SUBROSA_DG_DEVELOP)
  return 32 * KiB;
#endif  // defined(SUBROSA_DG_GPU) && !defined(SUBROSA_DG_DEVELOP)
}

inline constexpr Usize kGradientBatchSharedMemoryBudget{getGradientBatchSharedMemoryBudget()};
inline constexpr Usize kSharedMemoryAlignmentHeadroomBytes{1024};

static_assert(kDeviceMaxSharedMemoryBytes >= kElementBlockSharedMemoryBudget,
              "kDeviceMaxSharedMemoryBytes must be at least kElementBlockSharedMemoryBudget.");
static_assert(kGradientBatchSharedMemoryBudget <= kDeviceMaxSharedMemoryBytes,
              "kGradientBatchSharedMemoryBudget exceeds kDeviceMaxSharedMemoryBytes.");

template <int BasisFunctionNumber, int SharedRows = 0, int SharedCols = BasisFunctionNumber>
consteval int getVolumeElementBlock() {
  if constexpr (SharedRows > 0 && BasisFunctionNumber <= 64) {
    if constexpr (SharedMatrix<Real, SharedRows, SharedCols, 8>::kBufferBytes <= kElementBlockSharedMemoryBudget) {
      return 8;
    } else {
      return 4;
    }
  } else {
    return 4;
  }
}

template <int BasisFunctionNumber, int SharedRows = 0, int SharedCols = BasisFunctionNumber>
using VolumeWorkGroup = ElementWorkGroup<getVolumeElementBlock<BasisFunctionNumber, SharedRows, SharedCols>(),
                                         (BasisFunctionNumber > 64) ? 64 : 32>;

// Scale threads/element with N_p so SMEM-limited gradient blocks sustain 256 threads/block for N_p > 32 (16 warps/SM at
// 2 blocks/SM on A100) and 512 threads/block for N_p > 64 (16 warps/SM at 1 block/SM on A100 at 64 regs/thread) with
// zero extra shared memory.
template <int BasisFunctionNumber>
consteval int getGradientThreadPerElement() {
  if constexpr (BasisFunctionNumber > 64) {
    return 128;
  } else if constexpr (BasisFunctionNumber > 32) {
    return 64;
  } else {
    return 32;
  }
}

template <int BasisFunctionNumber, int SharedRows = 0, int SharedCols = BasisFunctionNumber>
using GradientWorkGroup = ElementWorkGroup<getVolumeElementBlock<BasisFunctionNumber, SharedRows, SharedCols>(),
                                           getGradientThreadPerElement<BasisFunctionNumber>()>;

template <int ConservedNumber, int Dimension, int Cols, int ElementBlock>
consteval int getGradientBatchSize() {
  if constexpr (SharedMatrix<Real, ConservedNumber * Dimension, Cols, ElementBlock>::kBufferBytes <=
                kGradientBatchSharedMemoryBudget) {
    return ConservedNumber * Dimension;
  } else if constexpr (SharedMatrix<Real, ConservedNumber, Cols, ElementBlock>::kBufferBytes <=
                       kGradientBatchSharedMemoryBudget) {
    return ConservedNumber;
  } else if constexpr (SharedMatrix<Real, Dimension, Cols, ElementBlock>::kBufferBytes <=
                       kGradientBatchSharedMemoryBudget) {
    return Dimension;
  } else {
    return 1;
  }
}

template <Usize BaseBytes, Usize StagingBytes, int MaxFaceQuadrature>
[[nodiscard]] consteval bool canStageFaceInShared() {
  return (MaxFaceQuadrature > 1) &&
         (BaseBytes + StagingBytes + kSharedMemoryAlignmentHeadroomBytes <= kDeviceMaxSharedMemoryBytes);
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
