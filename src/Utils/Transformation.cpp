/**
 * @file Transformation.cpp
 * @brief The source file for SubrosaDG class Transformation.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2025-02-22
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_TRANSFORMATION_CPP_
#define SUBROSA_DG_TRANSFORMATION_CPP_

#include <oneapi/tbb.h>

#include <Eigen/Core>
#include <cmath>
#include <cstddef>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <sycl/sycl.hpp>

#include "Utils/BasicDataType.cpp"
#include "Utils/MatrixDevice.cpp"

namespace SubrosaDG::Transformation {

struct Rotation {
  static void getMatrix(const Real angle, Eigen::Matrix<Real, 2, 2>& rotation_matrix) {
    const Real cos_angle = std::cos(angle);
    const Real sin_angle = std::sin(angle);
    rotation_matrix(0, 0) = cos_angle;
    rotation_matrix(0, 1) = -sin_angle;
    rotation_matrix(1, 0) = sin_angle;
    rotation_matrix(1, 1) = cos_angle;
  }
};

struct RotationDevice {
  static void getMatrix(const Real angle, const Device::DenseMatrixView<Real, 2, 2> rotation_matrix) {
    const Real cos_angle = sycl::cos(angle);
    const Real sin_angle = sycl::sin(angle);
    rotation_matrix(0, 0) = cos_angle;
    rotation_matrix(0, 1) = -sin_angle;
    rotation_matrix(1, 0) = sin_angle;
    rotation_matrix(1, 1) = cos_angle;
  }
};

struct AngleAxis {
  static void getMatrix(const Eigen::Vector<Real, 3>& axis, const Real angle,
                        Eigen::Matrix<Real, 3, 3>& rotation_matrix) {
    const Real cos_angle = std::cos(angle);
    const Real sin_angle = std::sin(angle);
    Eigen::Matrix<Real, 3, 3> axis_matrix;
    axis_matrix(0, 0) = 0.0_r;
    axis_matrix(0, 1) = -axis(2);
    axis_matrix(0, 2) = axis(1);
    axis_matrix(1, 0) = axis(2);
    axis_matrix(1, 1) = 0.0_r;
    axis_matrix(1, 2) = -axis(0);
    axis_matrix(2, 0) = -axis(1);
    axis_matrix(2, 1) = axis(0);
    axis_matrix(2, 2) = 0.0_r;
    rotation_matrix = Eigen::Matrix<Real, 3, 3>::Identity() + sin_angle * axis_matrix +
                      (1.0_r - cos_angle) * axis_matrix * axis_matrix;
  }
};

struct AngleAxisDevice {
  static void getMatrix(const Device::DenseVectorView<const Real, 3> axis, const Real angle,
                        const Device::DenseMatrixView<Real, 3, 3> rotation_matrix) {
    const Real cos_angle = sycl::cos(angle);
    const Real sin_angle = sycl::sin(angle);
    Device::StaticMatrix<Real, 3, 3> axis_matrix;
    axis_matrix(0, 0) = 0.0_r;
    axis_matrix(0, 1) = -axis(2);
    axis_matrix(0, 2) = axis(1);
    axis_matrix(1, 0) = axis(2);
    axis_matrix(1, 1) = 0.0_r;
    axis_matrix(1, 2) = -axis(0);
    axis_matrix(2, 0) = -axis(1);
    axis_matrix(2, 1) = axis(0);
    axis_matrix(2, 2) = 0.0_r;
    for (Isize m = 0; m < 3; m++) {
      for (Isize n = 0; n < 3; n++) {
        Real sum = 0.0_r;
        for (Isize k = 0; k < 3; k++) {
          sum += axis_matrix(m, k) * axis_matrix(k, n);
        }
        rotation_matrix(m, n) = (m == n ? 1.0_r : 0.0_r) + sin_angle * axis_matrix(m, n) + (1.0_r - cos_angle) * sum;
      }
    }
  }
};

}  // namespace SubrosaDG::Transformation

namespace SubrosaDG::Utils {

template <typename Scalar, int Rows, int Cols = 1>
inline void transferToDevice(const Eigen::Matrix<Scalar, Rows, Cols>& matrix_host,
                             Device::Matrix<Scalar, Rows, Cols>& matrix_device) {
  matrix_device.allocate();
  queue.memcpy(matrix_device.data(), matrix_host.data(), matrix_device.byteSize()).wait();
}

template <typename Scalar, int Rows, int Cols>
inline void transferToDeviceTranspose(const Eigen::Matrix<Scalar, Rows, Cols>& matrix_host,
                                      Device::Matrix<Scalar, Cols, Rows>& matrix_device) {
  matrix_device.allocate();
  Scalar* transpose_host = sycl::malloc_host<Scalar>(static_cast<std::size_t>(Rows * Cols), queue);
  Eigen::Map<Eigen::Matrix<Scalar, Cols, Rows>, Eigen::Unaligned> transpose_map(transpose_host);
  transpose_map = matrix_host.transpose();
  queue.memcpy(matrix_device.data(), transpose_host, matrix_device.byteSize()).wait();
  sycl::free(transpose_host, queue);
}

template <typename Scalar>
inline void transferToDevice(const Eigen::Array<Scalar, Eigen::Dynamic, 1>& array_host,
                             Device::Array<Scalar>& array_device) {
  array_device.resize(array_host.size());
  if (array_device.empty()) {
    return;
  }
  queue.memcpy(array_device.data(), array_host.data(), array_device.byteSize()).wait();
}

template <typename Scalar, int Rows, int Cols = 1>
inline void transferToDevice(const Eigen::Array<Eigen::Matrix<Scalar, Rows, Cols>, Eigen::Dynamic, 1>& array_host,
                             Device::Array<Scalar, Rows, Cols>& array_device) {
  array_device.resize(array_host.size());
  if (array_device.empty()) {
    return;
  }
  const std::size_t size = static_cast<std::size_t>(array_host.size());
  Scalar* array_span_host = sycl::malloc_host<Scalar>(size * static_cast<std::size_t>(Rows * Cols), queue);
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, static_cast<Isize>(size)), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          Eigen::Map<Eigen::Matrix<Scalar, Rows, Cols>, Eigen::Unaligned, Eigen::Stride<Eigen::Dynamic, Eigen::Dynamic>>
              array_span_map(array_span_host + i, Eigen::Stride<Eigen::Dynamic, Eigen::Dynamic>(
                                                      static_cast<Isize>(size) * Rows, static_cast<Isize>(size)));
          array_span_map = array_host(i);
        }
      });
  queue.memcpy(array_device.data(), array_span_host, array_device.byteSize()).wait();
  sycl::free(array_span_host, queue);
}

template <typename Scalar, int Rows, int Cols = 1>
inline void transferToHost(const Device::Matrix<Scalar, Rows, Cols>& matrix_device,
                           Eigen::Matrix<Scalar, Rows, Cols>& matrix_host) {
  if (matrix_device.empty()) {
    return;
  }
  queue.memcpy(matrix_host.data(), matrix_device.data(), matrix_device.byteSize()).wait();
}

template <typename Scalar>
inline void transferToHost(const Device::Array<Scalar>& array_device,
                           Eigen::Array<Scalar, Eigen::Dynamic, 1>& array_host) {
  if (array_device.empty()) {
    return;
  }
  queue.memcpy(array_host.data(), array_device.data(), array_device.byteSize()).wait();
}

template <typename Scalar, int Rows, int Cols = 1>
inline void transferToHost(const Device::Array<Scalar, Rows, Cols>& array_device,
                           Eigen::Array<Eigen::Matrix<Scalar, Rows, Cols>, Eigen::Dynamic, 1>& array_host) {
  if (array_device.empty()) {
    return;
  }
  const std::size_t size = static_cast<std::size_t>(array_host.size());
  Scalar* array_span_host = sycl::malloc_host<Scalar>(size * static_cast<std::size_t>(Rows * Cols), queue);
  queue.memcpy(array_span_host, array_device.data(), array_device.byteSize()).wait();
  tbb::parallel_for(
      tbb::blocked_range<Isize>(0, static_cast<Isize>(size)), [&](const tbb::blocked_range<Isize>& range) -> void {
        for (Isize i = range.begin(); i != range.end(); i++) {
          Eigen::Map<Eigen::Matrix<Scalar, Rows, Cols>, Eigen::Unaligned, Eigen::Stride<Eigen::Dynamic, Eigen::Dynamic>>
              array_span_map(array_span_host + i, Eigen::Stride<Eigen::Dynamic, Eigen::Dynamic>(
                                                      static_cast<Isize>(size) * Rows, static_cast<Isize>(size)));
          array_host(i) = array_span_map;
        }
      });
  sycl::free(array_span_host, queue);
}

template <typename Scalar, int Rows, int Cols = 1>
inline void checkDeviceData(const Eigen::Matrix<Scalar, Rows, Cols>& matrix_host,
                            const Device::Matrix<Scalar, Rows, Cols>& matrix_device,
                            const std::string_view variable_name) {
  Eigen::Matrix<Scalar, Rows, Cols> matrix_copy;
  queue.memcpy(matrix_copy.data(), matrix_device.data(), matrix_device.byteSize()).wait();
  if (!matrix_host.isApprox(matrix_copy, kRealTolerance)) {
    std::cerr << std::format("Device matrix {} does not match host matrix within tolerance!", variable_name) << '\n';
  }
  std::cout << std::format("Device matrix {} checkDeviceData passed!", variable_name) << '\n';
}

template <typename Scalar>
inline void checkDeviceData(const Eigen::Array<Scalar, Eigen::Dynamic, 1>& array_host,
                            const Device::Array<Scalar>& array_device, const std::string_view variable_name) {
  const std::size_t size = static_cast<std::size_t>(array_host.size());
  if (size == 0) {
    return;
  }
  Eigen::Array<Scalar, Eigen::Dynamic, 1> array_copy(size);
  queue.memcpy(array_copy.data(), array_device.data(), array_device.byteSize()).wait();
  if (!array_host.isApprox(array_copy, kRealTolerance)) {
    std::cerr << std::format("Device scalar array {} does not match host scalar array within tolerance!", variable_name)
              << '\n';
  }
  std::cout << std::format("Device scalar array {} checkDeviceData passed!", variable_name) << '\n';
}

template <typename Scalar, int Rows, int Cols = 1>
inline void checkDeviceData(const Eigen::Array<Eigen::Matrix<Scalar, Rows, Cols>, Eigen::Dynamic, 1>& array_host,
                            const Device::Array<Scalar, Rows, Cols>& array_device,
                            const std::string_view variable_name) {
  const std::size_t size = static_cast<std::size_t>(array_host.size());
  if (size == 0) {
    return;
  }
  Scalar* array_span_host = sycl::malloc_host<Scalar>(size * static_cast<std::size_t>(Rows * Cols), queue);
  queue.memcpy(array_span_host, array_device.data(), array_device.byteSize()).wait();
  for (Isize i = 0; i < array_host.size(); i++) {
    Eigen::Map<Eigen::Matrix<Scalar, Rows, Cols>, Eigen::Unaligned, Eigen::Stride<Eigen::Dynamic, Eigen::Dynamic>>
        array_span_map(array_span_host + i,
                       Eigen::Stride<Eigen::Dynamic, Eigen::Dynamic>(array_host.size() * Rows, array_host.size()));
    if (!array_host(i).isApprox(array_span_map, kRealTolerance)) {
      std::cerr << std::format("Device matrix array {} element {} does not match host array element within tolerance!",
                               variable_name, i)
                << '\n';
      break;
    }
  }
  sycl::free(array_span_host, queue);
  std::cout << std::format("Device matrix array {} checkDeviceData passed!", variable_name) << '\n';
}

}  // namespace SubrosaDG::Utils

#endif  // SUBROSA_DG_TRANSFORMATION_CPP_
