/**
 * @file test.h
 * @brief The header file for testing.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-05-14
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2023 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_TEST_H_
#define SUBROSA_DG_TEST_H_

// clang-format off

#include <gtest/gtest.h>
#include "basic/data_types.h"
#include "config/config_defines.h"
#include <array>
#include <string_view>
// clang-format on

inline constexpr SubrosaDG::Isize kDimention{2};

inline constexpr SubrosaDG::Isize kPolynomialOrder{2};

inline constexpr SubrosaDG::SimulationType kSimulationType{SubrosaDG::SimulationType::Euler};

inline constexpr SubrosaDG::NoVisFluxType kNoVisFluxType{SubrosaDG::NoVisFluxType::Central};

inline constexpr std::string_view kMeshFile{"build/out/test/mesh/test.msh"};

inline constexpr SubrosaDG::TimeIntegrationType kTimeIntegrationType{SubrosaDG::TimeIntegrationType::ExplicitEuler};

inline constexpr SubrosaDG::Usize kTimeIntegrationIteration{1000};

inline constexpr SubrosaDG::Real kTimeIntegrationCFL{0.1};

inline constexpr SubrosaDG::Isize kTimeIntegrationTolerance{-10};

inline constexpr std::array<std::string_view, 1> kBoundary{"bc-1"};

inline constexpr std::array<SubrosaDG::BoundaryType, 1> kBoundaryType{SubrosaDG::BoundaryType::Wall};

inline constexpr SubrosaDG::EquationOfState kThermodynamicModelEquationOfState{SubrosaDG::EquationOfState::IdealGas};

inline constexpr SubrosaDG::Real kThermodynamicModelGamma{1.4};

inline constexpr SubrosaDG::Real kThermodynamicModelCp{1.0};

inline constexpr SubrosaDG::Real kThermodynamicModelR{0.7142857142857143};

inline constexpr std::array<std::string_view, 1> kRegion{"vc-1"};

inline constexpr std::array<std::array<SubrosaDG::Real, 3>, 1> kInitialParameterU{{{1.0, 0.5, 0.0}}};

inline constexpr std::array<SubrosaDG::Real, 1> kInitialParameterRho{1.4};

inline constexpr std::array<SubrosaDG::Real, 1> kInitialParameterP{1.0};

inline constexpr std::array<SubrosaDG::Real, 1> kInitialParameterT{1.0};

inline constexpr std::array<SubrosaDG::Real, 3> kFarfieldParameterU{1.0, 0.5, 0.0};

inline constexpr SubrosaDG::Real kFarfieldParameterRho{1.4};

inline constexpr SubrosaDG::Real kFarfieldParameterP{1.0};

inline constexpr SubrosaDG::Real kFarfieldParameterT{1.0};

#endif  // SUBROSA_DG_TEST_H_
