/**
 * @file Polynomial.cpp
 * @brief The header file of SubrosaDG polynomial.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2026-04-17
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_POLYNOMIAL_CPP_
#define SUBROSA_DG_POLYNOMIAL_CPP_

#include <array>
#include <cmath>
#include <vector>

#include "Utils/BasicDataType.cpp"
#include "Utils/Constant.cpp"

namespace SubrosaDG {

inline Real power(const Real x, const Isize exponent) {
  Real result = 1.0_r;
  for (Isize i = 0; i < exponent; i++) {
    result *= x;
  }
  return result;
}

Real gamma(const Isize n) {
  Real result = 1.0_r;
  for (Isize i = 2; i < n; i++) {
    result *= static_cast<Real>(i);
  }
  return result;
}

struct Jacobi {
  static Real value(const Isize degree, const int alpha, const int beta, const Real x) {
    Real p0 = 1.0_r;
    if (degree == 0) {
      return p0;
    }
    Real p1 = ((alpha + beta + 2) * x + (alpha - beta)) / 2.0_r;
    if (degree == 1) {
      return p1;
    }

    for (Isize i = 1; i < degree; i++) {
      const Real v = 2.0_r * i + (alpha + beta);
      const Real a1 = 2.0_r * (i + 1.0_r) * (i + (alpha + beta + 1.0_r)) * v;
      const Real a2 = (v + 1.0_r) * (alpha * alpha - beta * beta);
      const Real a3 = v * (v + 1.0_r) * (v + 2.0_r);
      const Real a4 = 2.0_r * (i + alpha) * (i + beta) * (v + 2.0_r);

      const Real pn = ((a2 + a3 * x) * p1 - a4 * p0) / a1;
      p0 = p1;
      p1 = pn;
    }
    return p1;
  }

  static std::vector<Real> roots(const Isize degree, const int alpha, const int beta) {
    const Real tolerance = 4.0_r * kRealEpsilon;
    const Usize root_number = static_cast<Usize>(degree);
    const Usize n_points = alpha == beta ? root_number / 2 : root_number;
    std::vector<Real> x(root_number, 0.0_r);
    for (Usize k = 0; k < n_points; k++) {
      Real r = -std::cos(static_cast<Real>(2 * k + 1) / (2 * degree) * kPi);
      if (k > 0) {
        r = (r + x[k - 1]) / 2.0_r;
      }
      for (Isize iter = 1; iter < 1000; iter++) {
        Real s = 0.0_r;
        for (Usize i = 0; i < k; i++) {
          s += 1.0_r / (r - x[i]);
        }
        const Real derivative = (alpha + beta + degree + 1.0_r) * value(degree - 1, alpha + 1, beta + 1, r) / 2.0_r;
        const Real f = value(degree, alpha, beta, r);
        const Real delta = f / (f * s - derivative);
        r += delta;
        if (std::abs(delta) < tolerance) {
          break;
        }
      }
      x[k] = r;
    }
    for (Usize k = n_points; k < root_number; k++) {
      x[k] = -x[root_number - k - 1];
    }
    return x;
  }
};

template <int PolynomialOrder>
struct Bernstein {
  static Real value(const Isize index, const Real coordinate) {
    Real coefficient = 1.0_r;
    for (Isize i = 1; i <= index; i++) {
      coefficient *= static_cast<Real>(PolynomialOrder - i + 1) / static_cast<Real>(i);
    }
    return coefficient * power(coordinate, index) * power(1.0_r - coordinate, PolynomialOrder - index);
  }
};

// 1D Lagrange basis on equispaced reference nodes in [-1, 1].
template <int PolynomialOrder>
struct Lagrange {
  static_assert(PolynomialOrder >= 1, "Lagrange requires PolynomialOrder >= 1.");
  static constexpr int kNodeNumber{PolynomialOrder + 1};

  static consteval std::array<Real, kNodeNumber> getNodes() {
    std::array<Real, kNodeNumber> nodes{};
    for (Isize i = 0; i < kNodeNumber; i++) {
      nodes[static_cast<Usize>(i)] = -1.0_r + 2.0_r * static_cast<Real>(i) / static_cast<Real>(PolynomialOrder);
    }
    return nodes;
  }

  static consteval std::array<Real, kNodeNumber> getWeights() {
    constexpr std::array<Real, kNodeNumber> kNodeCoordinates{getNodes()};
    std::array<Real, kNodeNumber> weights{};
    for (Isize i = 0; i < kNodeNumber; i++) {
      Real denominator = 1.0_r;
      for (Isize j = 0; j < kNodeNumber; j++) {
        if (j != i) {
          denominator *= (kNodeCoordinates[static_cast<Usize>(i)] - kNodeCoordinates[static_cast<Usize>(j)]);
        }
      }
      weights[static_cast<Usize>(i)] = 1.0_r / denominator;
    }
    return weights;
  }

  static constexpr std::array<Real, kNodeNumber> kNodes{getNodes()};
  static constexpr std::array<Real, kNodeNumber> kWeights{getWeights()};

  static void value(const Real coordinate, std::array<Real, kNodeNumber>& basis_value) {
    for (Isize i = 0; i < kNodeNumber; i++) {
      Real product = kWeights[static_cast<Usize>(i)];
      for (Isize j = 0; j < kNodeNumber; j++) {
        if (j != i) {
          product *= (coordinate - kNodes[static_cast<Usize>(j)]);
        }
      }
      basis_value[static_cast<Usize>(i)] = product;
    }
  }

  // Evaluate both 1D Lagrange basis values and derivatives without division using the product rule.
  static void valueAndDerivative(const Real coordinate, std::array<Real, kNodeNumber>& basis_value,
                                 std::array<Real, kNodeNumber>& basis_derivative) {
    for (Isize i = 0; i < kNodeNumber; i++) {
      Real product = 1.0_r;
      Real derivative_sum = 0.0_r;
      for (Isize j = 0; j < kNodeNumber; j++) {
        if (j != i) {
          const Real factor = coordinate - kNodes[static_cast<Usize>(j)];
          derivative_sum = derivative_sum * factor + product;
          product *= factor;
        }
      }
      const Real weight = kWeights[static_cast<Usize>(i)];
      basis_value[static_cast<Usize>(i)] = weight * product;
      basis_derivative[static_cast<Usize>(i)] = weight * derivative_sum;
    }
  }

  // Select by value comparison so the small 1D basis array stays in registers instead of spilling to local memory.
  [[nodiscard]] static Real selectValue(const std::array<Real, kNodeNumber>& values, const Isize index) {
    Real result = values[0];
#pragma unroll
    for (Isize i = 1; i < kNodeNumber; i++) {
      if (index == i) {
        result = values[static_cast<Usize>(i)];
      }
    }
    return result;
  }
};

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_POLYNOMIAL_CPP_
