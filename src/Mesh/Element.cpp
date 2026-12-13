/**
 * @file Element.cpp
 * @brief The header file of Element.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2023-11-07
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
 * SubrosaDG is free software and is distributed under the MIT license.
 */

#ifndef SUBROSA_DG_ELEMENT_CPP_
#define SUBROSA_DG_ELEMENT_CPP_

#include <fmt/format.h>
#include <fmt/ranges.h>
#include <gmsh.h>

#include <Eigen/Core>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <magic_enum/magic_enum.hpp>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Mesh/ReadControl.cpp"
#include "Solver/SimulationControl.cpp"
#include "Utils/BasicDataType.cpp"
#include "Utils/Concept.cpp"
#include "Utils/Constant.cpp"
#include "Utils/Enum.cpp"

namespace SubrosaDG {

template <int Dimension>
struct HilbertCurve {
  static constexpr Usize kDimension{static_cast<Usize>(Dimension)};
  static constexpr int kBits{(Dimension == 3) ? 21 : 31};
  static constexpr std::uint32_t kMaxQuantizedInteger{(std::uint32_t{1} << kBits) - 1U};
  static constexpr double kMaxQuantizedCoordinate{static_cast<double>(kMaxQuantizedInteger)};

  [[nodiscard]] static std::uint64_t encode(std::array<std::uint32_t, kDimension> coordinates) {
    if constexpr (Dimension == 1) {
      return static_cast<std::uint64_t>(coordinates[0]);
    } else {
      constexpr std::uint32_t kMaxBit{std::uint32_t{1} << (kBits - 1)};
      // Skilling's AxestoTranspose transforms integer grid coordinates into transposed Hilbert bits.
      for (std::uint32_t bit = kMaxBit; bit > 1U; bit >>= 1U) {
        const std::uint32_t mask = bit - 1U;
        for (Usize axis = 0; axis < kDimension; axis++) {
          if ((coordinates[axis] & bit) != 0U) {
            coordinates[0] ^= mask;
          } else {
            const std::uint32_t exchange = (coordinates[0] ^ coordinates[axis]) & mask;
            coordinates[0] ^= exchange;
            coordinates[axis] ^= exchange;
          }
        }
      }
      for (Usize axis = 1; axis < kDimension; axis++) {
        coordinates[axis] ^= coordinates[axis - 1];
      }
      std::uint32_t gray_shift = 0U;
      for (std::uint32_t bit = kMaxBit; bit > 1U; bit >>= 1U) {
        if ((coordinates[kDimension - 1] & bit) != 0U) {
          gray_shift ^= bit - 1U;
        }
      }
      for (Usize axis = 0; axis < kDimension; axis++) {
        coordinates[axis] ^= gray_shift;
      }
      std::uint64_t key{0};
      for (int bit_index = kBits - 1; bit_index >= 0; bit_index--) {
        const std::uint32_t shift = static_cast<std::uint32_t>(bit_index);
        for (Usize axis = 0; axis < kDimension; axis++) {
          key = (key << 1U) | static_cast<std::uint64_t>((coordinates[axis] >> shift) & 1U);
        }
      }
      return key;
    }
  }
};

template <typename AdjacencyElementTrait, typename VolumeElementTrait>
inline std::pair<Isize, Isize> getAdjacencyElmentParentAndSelfSequence(const Isize adjacency_number) {
  if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Point ||
                AdjacencyElementTrait::kElementType == ElementEnum::Line) {
    return std::make_pair(adjacency_number / VolumeElementTrait::kAdjacencyNumber,
                          adjacency_number % VolumeElementTrait::kAdjacencyNumber);
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Triangle) {
    if constexpr (VolumeElementTrait::kElementType == ElementEnum::Tetrahedron) {
      return std::make_pair(adjacency_number / VolumeElementTrait::kAdjacencyNumber,
                            adjacency_number % VolumeElementTrait::kAdjacencyNumber);
    } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
      return std::make_pair(adjacency_number / (VolumeElementTrait::kAdjacencyNumber - 1),
                            adjacency_number % (VolumeElementTrait::kAdjacencyNumber - 1));
    }
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
    if constexpr (VolumeElementTrait::kElementType == ElementEnum::Pyramid) {
      return std::make_pair(adjacency_number, 4);
    } else if constexpr (VolumeElementTrait::kElementType == ElementEnum::Hexahedron) {
      return std::make_pair(adjacency_number / VolumeElementTrait::kAdjacencyNumber,
                            adjacency_number % VolumeElementTrait::kAdjacencyNumber);
    }
  }
}

template <typename AdjacencyElementTrait>
template <Is1dElement VolumeElementTrait>
inline void AdjacencyElementMeshSupplemental<AdjacencyElementTrait>::getAdjacencyElementPerVolumeInformationMap(
    const MeshPhysical& physical)
  requires Is0dElement<AdjacencyElementTrait>
{
  std::vector<std::size_t> element_tags;
  std::vector<std::size_t> element_node_tags;
  gmsh::model::mesh::getElementsByType(VolumeElementTrait::kGmshTypeNumber, element_tags, element_node_tags);
  std::vector<std::size_t> adjacency_node_tags;
  const auto element_number = static_cast<Usize>(element_tags.size());
  const auto all_adjacency_number = static_cast<Usize>(element_tags.size() * 2);
  for (Usize i = 0; i < element_number; i++) {
    adjacency_node_tags.emplace_back(element_node_tags[i * VolumeElementTrait::kAllNodeNumber]);
    adjacency_node_tags.emplace_back(element_node_tags[i * VolumeElementTrait::kAllNodeNumber + 1]);
  }
  for (Usize i = 0; i < all_adjacency_number; i++) {
    const auto point_tag = static_cast<Isize>(adjacency_node_tags[i]);
    if (!this->information_map_.contains(point_tag)) {
      this->information_map_[point_tag].node_tag_[0] = point_tag;
    } else {
      this->information_map_[point_tag].is_recorded_ = true;
    }
    const std::pair<Isize, Isize> parent_and_self_sequence =
        getAdjacencyElmentParentAndSelfSequence<AdjacencyElementTrait, VolumeElementTrait>(static_cast<Isize>(i));
    const auto parent_gmsh_tag = static_cast<Isize>(element_tags[static_cast<Usize>(parent_and_self_sequence.first)]);
    const auto parent_gmsh_physical_index =
        static_cast<Usize>(physical.gmsh_tag_to_element_physical_information_.at(parent_gmsh_tag).gmsh_physical_index_);
    this->information_map_[point_tag].parent_gmsh_tag_.emplace_back(parent_gmsh_tag);
    this->information_map_[point_tag].adjacency_sequence_.emplace_back(parent_and_self_sequence.second);
    this->information_map_[point_tag].parent_gmsh_type_.emplace_back(VolumeElementTrait::kGmshTypeNumber);
    if (physical.information_[static_cast<Usize>(parent_gmsh_physical_index) - 1].interior_condition_type_ ==
        InteriorConditionEnum::Rotate) {
      this->information_map_[point_tag].parent_interior_condition_type_.emplace_back(InteriorConditionEnum::Rotate);
    } else {
      this->information_map_[point_tag].parent_interior_condition_type_.emplace_back(InteriorConditionEnum::Static);
    }
  }
}

template <typename AdjacencyElementTrait>
template <Is2dElement VolumeElementTrait>
inline void AdjacencyElementMeshSupplemental<AdjacencyElementTrait>::getAdjacencyElementPerVolumeInformationMap(
    const MeshPhysical& physical)
  requires Is1dElement<AdjacencyElementTrait>
{
  std::vector<std::size_t> adjacency_node_tags;
  gmsh::model::mesh::getElementEdgeNodes(VolumeElementTrait::kGmshTypeNumber, adjacency_node_tags);
  std::vector<std::size_t> adjacency_basic_node_tags;
  gmsh::model::mesh::getElementEdgeNodes(VolumeElementTrait::kGmshTypeNumber, adjacency_basic_node_tags, -1, true);
  const auto all_adjacency_number =
      static_cast<Usize>(adjacency_node_tags.size() / AdjacencyElementTrait::kAllNodeNumber);
  std::vector<std::size_t> edge_tags;
  std::vector<int> edge_orientations;
  gmsh::model::mesh::getEdges(adjacency_basic_node_tags, edge_tags, edge_orientations);
  std::vector<std::size_t> element_tags;
  std::vector<std::size_t> element_node_tags;
  gmsh::model::mesh::getElementsByType(VolumeElementTrait::kGmshTypeNumber, element_tags, element_node_tags);
  for (Usize i = 0; i < all_adjacency_number; i++) {
    const auto edge_tag = static_cast<Isize>(edge_tags[i]);
    if (!this->information_map_.contains(edge_tag)) {
      for (Usize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
        this->information_map_[edge_tag].node_tag_[j] =
            static_cast<Isize>(adjacency_node_tags[i * AdjacencyElementTrait::kAllNodeNumber + j]);
      }
    } else {
      for (Usize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
        this->information_map_[edge_tag].right_node_tag_[j] =
            static_cast<Isize>(adjacency_node_tags[i * AdjacencyElementTrait::kAllNodeNumber + j]);
      }
      this->information_map_[edge_tag].is_recorded_ = true;
    }
    const std::pair<Isize, Isize> parent_and_self_sequence =
        getAdjacencyElmentParentAndSelfSequence<AdjacencyElementTrait, VolumeElementTrait>(static_cast<Isize>(i));
    const auto parent_gmsh_tag = static_cast<Isize>(element_tags[static_cast<Usize>(parent_and_self_sequence.first)]);
    const auto parent_gmsh_physical_index =
        static_cast<Usize>(physical.gmsh_tag_to_element_physical_information_.at(parent_gmsh_tag).gmsh_physical_index_);
    this->information_map_[edge_tag].parent_gmsh_tag_.emplace_back(parent_gmsh_tag);
    this->information_map_[edge_tag].adjacency_sequence_.emplace_back(parent_and_self_sequence.second);
    this->information_map_[edge_tag].parent_gmsh_type_.emplace_back(VolumeElementTrait::kGmshTypeNumber);
    if (physical.information_[static_cast<Usize>(parent_gmsh_physical_index) - 1].interior_condition_type_ ==
        InteriorConditionEnum::Rotate) {
      this->information_map_[edge_tag].parent_interior_condition_type_.emplace_back(InteriorConditionEnum::Rotate);
    } else {
      this->information_map_[edge_tag].parent_interior_condition_type_.emplace_back(InteriorConditionEnum::Static);
    }
  }
}

template <typename AdjacencyElementTrait>
template <Is3dElement VolumeElementTrait>
inline void AdjacencyElementMeshSupplemental<AdjacencyElementTrait>::getAdjacencyElementPerVolumeInformationMap(
    const MeshPhysical& physical)
  requires Is2dElement<AdjacencyElementTrait>
{
  std::vector<std::size_t> adjacency_node_tags;
  gmsh::model::mesh::getElementFaceNodes(VolumeElementTrait::kGmshTypeNumber, AdjacencyElementTrait::kBasicNodeNumber,
                                         adjacency_node_tags);
  std::vector<std::size_t> adjacency_basic_node_tags;
  gmsh::model::mesh::getElementFaceNodes(VolumeElementTrait::kGmshTypeNumber, AdjacencyElementTrait::kBasicNodeNumber,
                                         adjacency_basic_node_tags, -1, true);
  const auto all_adjacency_number =
      static_cast<Usize>(adjacency_node_tags.size() / AdjacencyElementTrait::kAllNodeNumber);
  std::vector<std::size_t> face_tags;
  std::vector<int> face_orientations;
  gmsh::model::mesh::getFaces(AdjacencyElementTrait::kBasicNodeNumber, adjacency_basic_node_tags, face_tags,
                              face_orientations);
  std::vector<std::size_t> element_tags;
  std::vector<std::size_t> element_node_tags;
  gmsh::model::mesh::getElementsByType(VolumeElementTrait::kGmshTypeNumber, element_tags, element_node_tags);
  std::array<std::size_t, AdjacencyElementTrait::kBasicNodeNumber> right_basic_node_tag;
  for (Usize i = 0; i < all_adjacency_number; i++) {
    const auto face_tag = static_cast<Isize>(face_tags[i]);
    if (!this->information_map_.contains(face_tag)) {
      for (Usize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
        this->information_map_[face_tag].node_tag_[j] =
            static_cast<Isize>(adjacency_node_tags[i * AdjacencyElementTrait::kAllNodeNumber + j]);
      }
    } else {
      if (this->information_map_[face_tag].is_recorded_) [[unlikely]] {
        throw std::runtime_error(fmt::format("The adjacency element with node tag {} is recorded more than twice.",
                                             fmt::join(this->information_map_[face_tag].node_tag_, " ")));
      }
      for (Usize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
        this->information_map_[face_tag].right_node_tag_[j] =
            static_cast<Isize>(adjacency_node_tags[i * AdjacencyElementTrait::kAllNodeNumber + j]);
      }
      for (Usize j = 0; j < AdjacencyElementTrait::kBasicNodeNumber; j++) {
        right_basic_node_tag[j] = adjacency_node_tags[i * AdjacencyElementTrait::kAllNodeNumber + j];
      }
      this->information_map_[face_tag].right_rotation_ = static_cast<Isize>(std::distance(
          right_basic_node_tag.begin(), std::find(right_basic_node_tag.begin(), right_basic_node_tag.end(),
                                                  this->information_map_[face_tag].node_tag_[0])));
      this->information_map_[face_tag].is_recorded_ = true;
    }
    const std::pair<Isize, Isize> parent_and_self_sequence =
        getAdjacencyElmentParentAndSelfSequence<AdjacencyElementTrait, VolumeElementTrait>(static_cast<Isize>(i));
    const auto parent_gmsh_tag = static_cast<Isize>(element_tags[static_cast<Usize>(parent_and_self_sequence.first)]);
    const auto parent_gmsh_physical_index =
        static_cast<Usize>(physical.gmsh_tag_to_element_physical_information_.at(parent_gmsh_tag).gmsh_physical_index_);
    this->information_map_[face_tag].parent_gmsh_tag_.emplace_back(parent_gmsh_tag);
    this->information_map_[face_tag].adjacency_sequence_.emplace_back(parent_and_self_sequence.second);
    this->information_map_[face_tag].parent_gmsh_type_.emplace_back(VolumeElementTrait::kGmshTypeNumber);
    if (physical.information_[static_cast<Usize>(parent_gmsh_physical_index) - 1].interior_condition_type_ ==
        InteriorConditionEnum::Rotate) {
      this->information_map_[face_tag].parent_interior_condition_type_.emplace_back(InteriorConditionEnum::Rotate);
    } else {
      this->information_map_[face_tag].parent_interior_condition_type_.emplace_back(InteriorConditionEnum::Static);
    }
  }
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMeshSupplemental<AdjacencyElementTrait>::fixAdjacencyElementInformationMap(
    const MeshPhysical& physical)
  requires Is0dElement<AdjacencyElementTrait>
{
  for (Isize i = 0; i < physical.number_; i++) {
    if (physical.information_[static_cast<Usize>(i)].boundary_condition_type_ != BoundaryConditionEnum::Periodic) {
      continue;
    }
    std::vector<int> entity_tags;
    gmsh::model::getEntitiesForPhysicalGroup(0, i + 1, entity_tags);
    std::vector<std::size_t> element_tags;
    std::vector<std::size_t> element_node_tags;
    gmsh::model::mesh::getElementsByType(AdjacencyElementTrait::kGmshTypeNumber, element_tags, element_node_tags);
    const std::pair<Isize, Isize> node_tag =
        std::make_pair(static_cast<Isize>(element_node_tags[0]), static_cast<Isize>(element_node_tags[1]));
    PerAdjacencyElementInformation<AdjacencyElementTrait>& master_information = this->information_map_[node_tag.first];
    const PerAdjacencyElementInformation<AdjacencyElementTrait>& slave_information =
        this->information_map_[node_tag.second];
    master_information.is_recorded_ = true;
    master_information.right_node_tag_ = slave_information.node_tag_;
    master_information.parent_gmsh_tag_.emplace_back(slave_information.parent_gmsh_tag_[0]);
    master_information.adjacency_sequence_.emplace_back(slave_information.adjacency_sequence_[0]);
    master_information.parent_gmsh_type_.emplace_back(slave_information.parent_gmsh_type_[0]);
    master_information.parent_interior_condition_type_.emplace_back(
        slave_information.parent_interior_condition_type_[0]);
    this->information_map_.erase(node_tag.second);
  }
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMeshSupplemental<AdjacencyElementTrait>::fixAdjacencyElementInformationMap(
    const MeshPhysical& physical)
  requires Is1dElement<AdjacencyElementTrait>
{
  for (Isize i = 0; i < physical.number_; i++) {
    if (physical.information_[static_cast<Usize>(i)].boundary_condition_type_ != BoundaryConditionEnum::Periodic) {
      continue;
    }
    std::vector<int> entity_tags;
    gmsh::model::getEntitiesForPhysicalGroup(AdjacencyElementTrait::kDimension, i + 1, entity_tags);
    std::vector<int> entity_tags_master;
    gmsh::model::mesh::getPeriodic(AdjacencyElementTrait::kDimension, entity_tags, entity_tags_master);
    std::unordered_map<int, int> periodic_entity_tag_map;
    for (Usize j = 0; j < entity_tags.size(); j++) {
      if (entity_tags[j] != entity_tags_master[j]) {
        periodic_entity_tag_map[entity_tags[j]] = entity_tags_master[j];
      }
    }
    for (const auto [entity_tag, entity_tag_master] : periodic_entity_tag_map) {
      std::vector<std::size_t> element_tags_master;
      std::vector<std::size_t> element_node_tags_master;
      gmsh::model::mesh::getElementsByType(AdjacencyElementTrait::kGmshTypeNumber, element_tags_master,
                                           element_node_tags_master, entity_tag_master);
      if (element_tags_master.empty()) {
        continue;
      }
      int tag_master = 0;
      std::vector<std::size_t> node_tags;
      std::vector<std::size_t> node_tags_master;
      std::vector<double> affine_transform;
      gmsh::model::mesh::getPeriodicNodes(AdjacencyElementTrait::kDimension, entity_tag, tag_master, node_tags,
                                          node_tags_master, affine_transform);
      std::unordered_map<std::size_t, std::size_t> node_tags_map;
      for (Usize j = 0; j < node_tags.size(); j++) {
        node_tags_map[node_tags_master[j]] = node_tags[j];
      }
      const Usize element_number = static_cast<Usize>(element_tags_master.size());
      std::vector<std::size_t> basic_node_tags_master(element_number * AdjacencyElementTrait::kBasicNodeNumber);
      std::vector<std::size_t> basic_node_tags(element_number * AdjacencyElementTrait::kBasicNodeNumber);
      for (Usize j = 0; j < element_number; j++) {
        for (Usize k = 0; k < AdjacencyElementTrait::kBasicNodeNumber; k++) {
          const std::size_t node_tag_master = element_node_tags_master[j * AdjacencyElementTrait::kAllNodeNumber + k];
          basic_node_tags_master[j * AdjacencyElementTrait::kBasicNodeNumber + k] = node_tag_master;
          basic_node_tags[j * AdjacencyElementTrait::kBasicNodeNumber + k] = node_tags_map.at(node_tag_master);
        }
      }
      std::vector<std::size_t> edge_tags_master;
      std::vector<int> edge_orientations_master;
      gmsh::model::mesh::getEdges(basic_node_tags_master, edge_tags_master, edge_orientations_master);
      std::vector<std::size_t> edge_tags;
      std::vector<int> edge_orientations;
      gmsh::model::mesh::getEdges(basic_node_tags, edge_tags, edge_orientations);
      for (Usize j = 0; j < element_number; j++) {
        const Isize edge_tag_master = static_cast<Isize>(edge_tags_master[j]);
        const Isize edge_tag = static_cast<Isize>(edge_tags[j]);
        PerAdjacencyElementInformation<AdjacencyElementTrait>& master_information =
            this->information_map_.at(edge_tag_master);
        const PerAdjacencyElementInformation<AdjacencyElementTrait>& slave_information =
            this->information_map_.at(edge_tag);
        master_information.is_recorded_ = true;
        master_information.right_node_tag_ = slave_information.node_tag_;
        master_information.parent_gmsh_tag_.emplace_back(slave_information.parent_gmsh_tag_[0]);
        master_information.adjacency_sequence_.emplace_back(slave_information.adjacency_sequence_[0]);
        master_information.parent_gmsh_type_.emplace_back(slave_information.parent_gmsh_type_[0]);
        master_information.parent_interior_condition_type_.emplace_back(
            slave_information.parent_interior_condition_type_[0]);
        this->information_map_.erase(edge_tag);
      }
    }
  }
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMeshSupplemental<AdjacencyElementTrait>::fixAdjacencyElementInformationMap(
    const MeshPhysical& physical)
  requires Is2dElement<AdjacencyElementTrait>
{
  for (Isize i = 0; i < physical.number_; i++) {
    if (physical.information_[static_cast<Usize>(i)].boundary_condition_type_ != BoundaryConditionEnum::Periodic) {
      continue;
    }
    std::vector<int> entity_tags;
    gmsh::model::getEntitiesForPhysicalGroup(AdjacencyElementTrait::kDimension, i + 1, entity_tags);
    std::vector<int> entity_tags_master;
    gmsh::model::mesh::getPeriodic(AdjacencyElementTrait::kDimension, entity_tags, entity_tags_master);
    // NOTE: Here the entity_tags contains both master and slave entity tags, and the order is not guaranteed.
    // So we have to find the master entity (entity_tags_master) which contains only master entity tags.
    std::unordered_map<int, int> periodic_entity_tag_map;
    for (Usize j = 0; j < entity_tags.size(); j++) {
      if (entity_tags[j] != entity_tags_master[j]) {
        periodic_entity_tag_map[entity_tags[j]] = entity_tags_master[j];
      }
    }
    for (const auto [entity_tag, entity_tag_master] : periodic_entity_tag_map) {
      std::vector<std::size_t> element_tags_master;
      std::vector<std::size_t> element_node_tags_master;
      gmsh::model::mesh::getElementsByType(AdjacencyElementTrait::kGmshTypeNumber, element_tags_master,
                                           element_node_tags_master, entity_tag_master);
      if (element_tags_master.empty()) {
        continue;
      }
      int tag_master = 0;
      std::vector<std::size_t> node_tags;
      std::vector<std::size_t> node_tags_master;
      std::vector<double> affine_transform;
      gmsh::model::mesh::getPeriodicNodes(AdjacencyElementTrait::kDimension, entity_tag, tag_master, node_tags,
                                          node_tags_master, affine_transform);
      std::unordered_map<std::size_t, std::size_t> node_tags_map;
      for (Usize j = 0; j < node_tags.size(); j++) {
        node_tags_map[node_tags_master[j]] = node_tags[j];
      }
      const Usize element_number = static_cast<Usize>(element_tags_master.size());
      std::vector<std::size_t> basic_node_tags_master(element_number * AdjacencyElementTrait::kBasicNodeNumber);
      std::vector<std::size_t> basic_node_tags(element_number * AdjacencyElementTrait::kBasicNodeNumber);
      for (Usize j = 0; j < element_number; j++) {
        for (Usize k = 0; k < AdjacencyElementTrait::kBasicNodeNumber; k++) {
          const std::size_t node_tag_master = element_node_tags_master[j * AdjacencyElementTrait::kAllNodeNumber + k];
          basic_node_tags_master[j * AdjacencyElementTrait::kBasicNodeNumber + k] = node_tag_master;
          basic_node_tags[j * AdjacencyElementTrait::kBasicNodeNumber + k] = node_tags_map.at(node_tag_master);
        }
      }
      std::vector<std::size_t> face_tags_master;
      std::vector<int> face_orientations_master;
      gmsh::model::mesh::getFaces(AdjacencyElementTrait::kBasicNodeNumber, basic_node_tags_master, face_tags_master,
                                  face_orientations_master);
      std::vector<std::size_t> face_tags;
      std::vector<int> face_orientations;
      gmsh::model::mesh::getFaces(AdjacencyElementTrait::kBasicNodeNumber, basic_node_tags, face_tags,
                                  face_orientations);
      for (Usize j = 0; j < element_number; j++) {
        const Isize face_tag_master = static_cast<Isize>(face_tags_master[j]);
        const Isize face_tag = static_cast<Isize>(face_tags[j]);
        PerAdjacencyElementInformation<AdjacencyElementTrait>& master_information =
            this->information_map_.at(face_tag_master);
        const PerAdjacencyElementInformation<AdjacencyElementTrait>& slave_information =
            this->information_map_.at(face_tag);
        master_information.is_recorded_ = true;
        master_information.right_node_tag_ = slave_information.node_tag_;
        const Isize mapped_first_node_tag =
            static_cast<Isize>(node_tags_map.at(static_cast<std::size_t>(master_information.node_tag_[0])));
        master_information.right_rotation_ = static_cast<Isize>(
            std::distance(slave_information.node_tag_.begin(),
                          std::find(slave_information.node_tag_.begin(),
                                    slave_information.node_tag_.begin() + AdjacencyElementTrait::kBasicNodeNumber,
                                    mapped_first_node_tag)));
        master_information.parent_gmsh_tag_.emplace_back(slave_information.parent_gmsh_tag_[0]);
        master_information.adjacency_sequence_.emplace_back(slave_information.adjacency_sequence_[0]);
        master_information.parent_gmsh_type_.emplace_back(slave_information.parent_gmsh_type_[0]);
        master_information.parent_interior_condition_type_.emplace_back(
            slave_information.parent_interior_condition_type_[0]);
        this->information_map_.erase(face_tag);
      }
    }
  }
}

template <typename AdjacencyElementTrait>
template <MeshModelEnum MeshModelType>
inline void AdjacencyElementMeshSupplemental<AdjacencyElementTrait>::getAdjacencyElementMeshSupplemental(
    const MeshPhysical& physical) {
  if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Point) {
    this->template getAdjacencyElementPerVolumeInformationMap<VolumeLineTrait<AdjacencyElementTrait::kPolynomialOrder>>(
        physical);
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Line) {
    if constexpr (HasTriangle<MeshModelType>) {
      this->template getAdjacencyElementPerVolumeInformationMap<
          VolumeTriangleTrait<AdjacencyElementTrait::kPolynomialOrder>>(physical);
    }
    if constexpr (HasQuadrangle<MeshModelType>) {
      this->template getAdjacencyElementPerVolumeInformationMap<
          VolumeQuadrangleTrait<AdjacencyElementTrait::kPolynomialOrder>>(physical);
    }
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Triangle) {
    if constexpr (HasTetrahedron<MeshModelType>) {
      this->template getAdjacencyElementPerVolumeInformationMap<
          VolumeTetrahedronTrait<AdjacencyElementTrait::kPolynomialOrder>>(physical);
    }
    if constexpr (HasPyramid<MeshModelType>) {
      this->template getAdjacencyElementPerVolumeInformationMap<
          VolumePyramidTrait<AdjacencyElementTrait::kPolynomialOrder>>(physical);
    }
  } else if constexpr (AdjacencyElementTrait::kElementType == ElementEnum::Quadrangle) {
    if constexpr (HasPyramid<MeshModelType>) {
      this->template getAdjacencyElementPerVolumeInformationMap<
          VolumePyramidTrait<AdjacencyElementTrait::kPolynomialOrder>>(physical);
    }
    if constexpr (HasHexahedron<MeshModelType>) {
      this->template getAdjacencyElementPerVolumeInformationMap<
          VolumeHexahedronTrait<AdjacencyElementTrait::kPolynomialOrder>>(physical);
    }
  }
  this->fixAdjacencyElementInformationMap(physical);
  for (const auto& [adjacency_tag, per_adjacency_element_information] : this->information_map_) {
    if (per_adjacency_element_information.is_recorded_) {
      if (per_adjacency_element_information.parent_interior_condition_type_[0] == InteriorConditionEnum::Static &&
          per_adjacency_element_information.parent_interior_condition_type_[1] == InteriorConditionEnum::Static) {
        this->interior_static_tag_.emplace_back(adjacency_tag);
      } else if (per_adjacency_element_information.parent_interior_condition_type_[0] ==
                     InteriorConditionEnum::Rotate &&
                 per_adjacency_element_information.parent_interior_condition_type_[1] ==
                     InteriorConditionEnum::Rotate) {
        this->interior_rotate_tag_.emplace_back(adjacency_tag);
      } else {
        this->interface_tag_.emplace_back(adjacency_tag);
      }
    } else {
      if (per_adjacency_element_information.parent_interior_condition_type_[0] == InteriorConditionEnum::Static) {
        this->boundary_static_tag_.emplace_back(adjacency_tag);
      } else {
        this->boundary_rotate_tag_.emplace_back(adjacency_tag);
      }
    }
  }
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMeshSupplemental<AdjacencyElementTrait>::sortAdjacencyElementTag(
    const MeshPhysical& physical) {
  const auto get_interior_sort_key = [&](const Isize tag) -> std::array<Isize, 4> {
    const PerAdjacencyElementInformation<AdjacencyElementTrait>& adjacency_element_information =
        this->information_map_.at(tag);
    return {
        adjacency_element_information.parent_gmsh_type_[0],
        adjacency_element_information.adjacency_sequence_[0],
        physical.gmsh_tag_to_element_physical_information_.at(adjacency_element_information.parent_gmsh_tag_[0])
            .element_index_,
        physical.gmsh_tag_to_element_physical_information_.at(adjacency_element_information.parent_gmsh_tag_[1])
            .element_index_,
    };
  };
  std::ranges::sort(this->interior_static_tag_, {}, get_interior_sort_key);
  std::ranges::sort(this->interior_rotate_tag_, {}, get_interior_sort_key);

  if (!this->boundary_static_tag_.empty() || !this->boundary_rotate_tag_.empty()) {
    std::vector<std::size_t> element_tags;
    std::vector<std::size_t> node_tags;
    gmsh::model::mesh::getElementsByType(AdjacencyElementTrait::kGmshTypeNumber, element_tags, node_tags);
    std::unordered_map<unordered_array<Isize, AdjacencyElementTrait::kBasicNodeNumber>, Isize> node_tag_element_map;
    for (std::size_t i = 0; i < element_tags.size(); i++) {
      unordered_array<Isize, AdjacencyElementTrait::kBasicNodeNumber> node_tag;
      for (Isize j = 0; j < AdjacencyElementTrait::kBasicNodeNumber; j++) {
        node_tag[static_cast<Usize>(j)] =
            static_cast<Isize>(node_tags[i * AdjacencyElementTrait::kAllNodeNumber + static_cast<std::size_t>(j)]);
      }
      node_tag_element_map[node_tag] = static_cast<Isize>(element_tags[i]);
    }
    const auto resolve_boundary_gmsh_tag = [&](const std::vector<Isize>& boundary_tags) -> void {
      for (const Isize boundary_tag : boundary_tags) {
        PerAdjacencyElementInformation<AdjacencyElementTrait>& adjacency_element_information =
            this->information_map_.at(boundary_tag);
        unordered_array<Isize, AdjacencyElementTrait::kBasicNodeNumber> node_tag;
        for (Isize j = 0; j < AdjacencyElementTrait::kBasicNodeNumber; j++) {
          node_tag[static_cast<Usize>(j)] = adjacency_element_information.node_tag_[static_cast<Usize>(j)];
        }
        try {
          adjacency_element_information.gmsh_tag_ = node_tag_element_map.at(node_tag);
        } catch (const std::out_of_range& error) {
          throw std::runtime_error(
              fmt::format("Cannot find adjacency element with node tag: {}. Check your physical group definition or "
                          "computational mesh type.",
                          fmt::join(node_tag, " ")));
        }
      }
    };
    resolve_boundary_gmsh_tag(this->boundary_static_tag_);
    resolve_boundary_gmsh_tag(this->boundary_rotate_tag_);
    const auto get_boundary_sort_key = [&](const Isize tag) -> std::array<Isize, 4> {
      const PerAdjacencyElementInformation<AdjacencyElementTrait>& adjacency_element_information =
          this->information_map_.at(tag);
      const Usize gmsh_physical_index = static_cast<Usize>(
          physical.gmsh_tag_to_element_physical_information_.at(adjacency_element_information.gmsh_tag_)
              .gmsh_physical_index_);
      return {
          static_cast<Isize>(physical.information_[gmsh_physical_index - 1].boundary_condition_type_),
          adjacency_element_information.parent_gmsh_type_[0],
          adjacency_element_information.adjacency_sequence_[0],
          physical.gmsh_tag_to_element_physical_information_.at(adjacency_element_information.parent_gmsh_tag_[0])
              .element_index_,
      };
    };
    std::ranges::sort(this->boundary_static_tag_, {}, get_boundary_sort_key);
    std::ranges::sort(this->boundary_rotate_tag_, {}, get_boundary_sort_key);
  }

  const auto get_interface_sort_key = [&](const Isize tag) -> std::array<Isize, 4> {
    const PerAdjacencyElementInformation<AdjacencyElementTrait>& adjacency_element_information =
        this->information_map_.at(tag);
    const Usize static_parent =
        adjacency_element_information.parent_interior_condition_type_[0] == InteriorConditionEnum::Static ? 0 : 1;
    const Usize rotate_parent = 1 - static_parent;
    return {
        adjacency_element_information.parent_gmsh_type_[static_parent],
        adjacency_element_information.adjacency_sequence_[static_parent],
        physical.gmsh_tag_to_element_physical_information_
            .at(adjacency_element_information.parent_gmsh_tag_[static_parent])
            .element_index_,
        physical.gmsh_tag_to_element_physical_information_
            .at(adjacency_element_information.parent_gmsh_tag_[rotate_parent])
            .element_index_,
    };
  };
  std::ranges::sort(this->interface_tag_, {}, get_interface_sort_key);
}

template <typename VolumeElementTrait>
inline void VolumeElementMesh<VolumeElementTrait>::reorderVolumeElementIndicesByHilbert(
    std::vector<std::size_t>& source_indices, const std::vector<std::size_t>& element_tags,
    const std::vector<std::size_t>& node_tags,
    const Eigen::Matrix<Real, VolumeElementTrait::kDimension, Eigen::Dynamic>& node_coordinate) {
  if (source_indices.size() <= 1) {
    return;
  }
  using Hilbert = HilbertCurve<VolumeElementTrait::kDimension>;
  constexpr int kDimension = VolumeElementTrait::kDimension;
  constexpr Real kInverseBasicNodeNumber = 1.0_r / static_cast<Real>(VolumeElementTrait::kBasicNodeNumber);

  // Use only corner vertices (kBasicNodeNumber) so P1..P5 meshes of the same geometry produce the exact same order.
  std::vector<Eigen::Vector<Real, kDimension>> centroids(source_indices.size());
  Eigen::Vector<Real, kDimension> min_coordinate = Eigen::Vector<Real, kDimension>::Constant(kRealMax);
  Eigen::Vector<Real, kDimension> max_coordinate = Eigen::Vector<Real, kDimension>::Constant(-kRealMax);
  for (std::size_t k = 0; k < source_indices.size(); k++) {
    const std::size_t source_index = source_indices[k];
    Eigen::Vector<Real, kDimension> centroid = Eigen::Vector<Real, kDimension>::Zero();
    for (Isize j = 0; j < VolumeElementTrait::kBasicNodeNumber; j++) {
      const Isize node_tag =
          static_cast<Isize>(node_tags[source_index * static_cast<std::size_t>(VolumeElementTrait::kAllNodeNumber) +
                                       static_cast<std::size_t>(j)]);
      centroid += node_coordinate.col(node_tag - 1);
    }
    centroid *= kInverseBasicNodeNumber;
    centroids[k] = centroid;
    min_coordinate = min_coordinate.cwiseMin(centroid);
    max_coordinate = max_coordinate.cwiseMax(centroid);
  }

  std::vector<std::uint64_t> hilbert_keys(element_tags.size());
  const Eigen::Vector<Real, kDimension> span = max_coordinate - min_coordinate;
  for (std::size_t k = 0; k < source_indices.size(); k++) {
    std::array<std::uint32_t, Hilbert::kDimension> quantized_coordinate{};
    for (Isize axis = 0; axis < kDimension; axis++) {
      if (span(axis) > 0.0_r) {
        const double normalized = std::clamp(
            static_cast<double>(centroids[k](axis) - min_coordinate(axis)) / static_cast<double>(span(axis)), 0.0, 1.0);
        quantized_coordinate[static_cast<Usize>(axis)] = std::min(
            static_cast<std::uint32_t>(normalized * Hilbert::kMaxQuantizedCoordinate), Hilbert::kMaxQuantizedInteger);
      } else {
        quantized_coordinate[static_cast<Usize>(axis)] = 0U;
      }
    }
    hilbert_keys[source_indices[k]] = Hilbert::encode(quantized_coordinate);
  }
  std::ranges::sort(source_indices, {}, [&](const std::size_t source_index) -> std::pair<std::uint64_t, std::size_t> {
    return {hilbert_keys[source_index], element_tags[source_index]};
  });
}

template <typename VolumeElementTrait>
inline void VolumeElementMesh<VolumeElementTrait>::getVolumeElementMesh(
    const Eigen::Matrix<Real, VolumeElementTrait::kDimension, Eigen::Dynamic>& node_coordinate,
    MeshPhysical& physical) {
  std::vector<std::size_t> element_tags;
  std::vector<std::size_t> node_tags;
  gmsh::model::mesh::getElementsByType(VolumeElementTrait::kGmshTypeNumber, element_tags, node_tags);
  this->number_ = static_cast<Isize>(element_tags.size());
  if (this->number_ == 0) [[unlikely]] {
    throw std::runtime_error(
        std::format("{} element number is zero.", magic_enum::enum_name(VolumeElementTrait::kElementType)));
  }
  this->gmsh_tag_.resize(this->number_);
  this->jacobian_determinant_multiply_weight_.resize(this->number_);
  this->node_coordinate_.resize(this->number_);
  this->quadrature_node_coordinate_.resize(this->number_);
  this->local_mass_matrix_inverse_.resize(this->number_);
  this->jacobian_transpose_inverse_multiply_determinate_and_weight_.resize(this->number_);
  this->node_coordinate_initial_.resize(this->number_);
  std::vector<std::size_t> static_element_index;
  std::vector<std::size_t> rotate_element_index;
  for (Isize i = 0; i < this->number_; i++) {
    const auto gmsh_tag = static_cast<Isize>(element_tags[static_cast<Usize>(i)]);
    const auto gmsh_physical_index =
        static_cast<Usize>(physical.gmsh_tag_to_element_physical_information_.at(gmsh_tag).gmsh_physical_index_);
    if (physical.information_[static_cast<Usize>(gmsh_physical_index) - 1].interior_condition_type_ ==
        InteriorConditionEnum::Rotate) {
      rotate_element_index.emplace_back(i);
    } else {
      static_element_index.emplace_back(i);
    }
  }
  reorderVolumeElementIndicesByHilbert(static_element_index, element_tags, node_tags, node_coordinate);
  reorderVolumeElementIndicesByHilbert(rotate_element_index, element_tags, node_tags, node_coordinate);
  this->static_number_ = static_cast<Isize>(static_element_index.size());
  this->rotate_number_ = static_cast<Isize>(rotate_element_index.size());
  this->jacobian_transpose_inverse_multiply_determinate_and_weight_initial_.resize(this->rotate_number_);
  std::size_t source_element_index;
  for (Isize i = 0; i < this->number_; i++) {
    if (i < this->static_number_) {
      source_element_index = static_element_index[static_cast<Usize>(i)];
    } else {
      source_element_index = rotate_element_index[static_cast<Usize>(i - this->static_number_)];
    }
    this->gmsh_tag_(i) = static_cast<Isize>(element_tags[source_element_index]);
    physical.gmsh_tag_to_element_physical_information_[this->gmsh_tag_(i)].element_index_ = i;
    for (Isize j = 0; j < VolumeElementTrait::kAllNodeNumber; j++) {
      const auto node_tag = static_cast<Isize>(
          node_tags[source_element_index * VolumeElementTrait::kAllNodeNumber + static_cast<Usize>(j)]);
      this->node_coordinate_(i).col(j) = node_coordinate.col(node_tag - 1);
    }
    this->node_coordinate_initial_(i) = this->node_coordinate_(i);
  }
  this->computeVolumeElementQuadratureNodeCoordinate();
  this->computeVolumeElementJacobian();
  this->computeVolumeElementLocalMassMatrixInverse();
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMesh<AdjacencyElementTrait>::getAdjacencyElementInteriorMesh(
    const Eigen::Matrix<Real, AdjacencyElementTrait::kDimension + 1, Eigen::Dynamic>& node_coordinate,
    const AdjacencyElementMeshSupplemental<AdjacencyElementTrait>& adjacency_element_mesh_supplemental,
    MeshPhysical& physical) {
  std::size_t max_tag;
  gmsh::model::mesh::getMaxElementTag(max_tag);
  const int entity_tag = gmsh::model::addDiscreteEntity(AdjacencyElementTrait::kDimension);
  std::vector<std::size_t> interior_gmsh_tag(static_cast<Usize>(this->interior_number_));
  std::vector<std::size_t> interior_node_tag(
      static_cast<Usize>(this->interior_number_ * AdjacencyElementTrait::kAllNodeNumber));
  Isize interior_tag;
  for (Isize i = 0; i < this->interior_number_; i++) {
    const Isize element_index = i;
    if (i < this->interior_static_number_) {
      interior_tag = adjacency_element_mesh_supplemental.interior_static_tag_[static_cast<Usize>(i)];
    } else {
      interior_tag = adjacency_element_mesh_supplemental
                         .interior_rotate_tag_[static_cast<Usize>(i - this->interior_static_number_)];
    }
    this->gmsh_tag_(element_index) = static_cast<Isize>(max_tag) + i + 1;
    interior_gmsh_tag[static_cast<Usize>(i)] = static_cast<std::size_t>(this->gmsh_tag_(element_index));
    const PerAdjacencyElementInformation<AdjacencyElementTrait>& adjacency_element_information =
        adjacency_element_mesh_supplemental.information_map_.at(interior_tag);
    for (Isize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
      this->node_coordinate_(element_index).col(j) =
          node_coordinate.col(adjacency_element_information.node_tag_[static_cast<Usize>(j)] - 1);
      this->node_tag_(element_index)(j) = adjacency_element_information.node_tag_[static_cast<Usize>(j)];
      interior_node_tag[static_cast<Usize>(i * AdjacencyElementTrait::kAllNodeNumber + j)] =
          static_cast<std::size_t>(adjacency_element_information.node_tag_[static_cast<Usize>(j)]);
    }
    this->adjacency_right_rotation_(element_index) = adjacency_element_information.right_rotation_;
    this->left_parent_(element_index) = {.index_ = physical.gmsh_tag_to_element_physical_information_
                                                       .at(adjacency_element_information.parent_gmsh_tag_[0])
                                                       .element_index_,
                                         .adjacency_sequence_ = adjacency_element_information.adjacency_sequence_[0],
                                         .gmsh_type_ = adjacency_element_information.parent_gmsh_type_[0]};
    this->right_parent_(element_index) = {.index_ = physical.gmsh_tag_to_element_physical_information_
                                                        .at(adjacency_element_information.parent_gmsh_tag_[1])
                                                        .element_index_,
                                          .adjacency_sequence_ = adjacency_element_information.adjacency_sequence_[1],
                                          .gmsh_type_ = adjacency_element_information.parent_gmsh_type_[1]};
    this->node_coordinate_initial_(element_index) = this->node_coordinate_(element_index);
  }
  gmsh::model::mesh::addElementsByType(entity_tag, AdjacencyElementTrait::kGmshTypeNumber, interior_gmsh_tag,
                                       interior_node_tag);
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMesh<AdjacencyElementTrait>::getAdjacencyElementBoundaryMesh(
    const Eigen::Matrix<Real, AdjacencyElementTrait::kDimension + 1, Eigen::Dynamic>& node_coordinate,
    const AdjacencyElementMeshSupplemental<AdjacencyElementTrait>& adjacency_element_mesh_supplemental,
    MeshPhysical& physical) {
  Isize boundary_tag;
  for (Isize i = 0; i < this->boundary_number_; i++) {
    const Isize element_index = i + this->interior_number_;
    if (i < this->boundary_static_number_) {
      boundary_tag = adjacency_element_mesh_supplemental.boundary_static_tag_[static_cast<Usize>(i)];
    } else {
      boundary_tag = adjacency_element_mesh_supplemental
                         .boundary_rotate_tag_[static_cast<Usize>(i - this->boundary_static_number_)];
    }
    const PerAdjacencyElementInformation<AdjacencyElementTrait>& adjacency_element_information =
        adjacency_element_mesh_supplemental.information_map_.at(boundary_tag);
    for (Isize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
      this->node_coordinate_(element_index).col(j) =
          node_coordinate.col(adjacency_element_information.node_tag_[static_cast<Usize>(j)] - 1);
      this->node_tag_(element_index)(j) = adjacency_element_information.node_tag_[static_cast<Usize>(j)];
    }
    this->gmsh_tag_(element_index) = adjacency_element_information.gmsh_tag_;
    const Usize gmsh_physical_index = static_cast<Usize>(
        physical.gmsh_tag_to_element_physical_information_.at(this->gmsh_tag_(element_index)).gmsh_physical_index_);
    this->gmsh_physical_index_(element_index) = static_cast<Isize>(gmsh_physical_index);
    this->boundary_condition_type_(element_index) =
        physical.information_[gmsh_physical_index - 1].boundary_condition_type_;
    if constexpr (AdjacencyElementTrait::kDimension >= 1) {
      physical.information_[gmsh_physical_index - 1]
          .template getBoundaryIndex<AdjacencyElementTrait::kElementType>()
          .emplace_back(i);
    }
    this->left_parent_(element_index) = {.index_ = physical.gmsh_tag_to_element_physical_information_
                                                       .at(adjacency_element_information.parent_gmsh_tag_[0])
                                                       .element_index_,
                                         .adjacency_sequence_ = adjacency_element_information.adjacency_sequence_[0],
                                         .gmsh_type_ = adjacency_element_information.parent_gmsh_type_[0]};
    this->node_coordinate_initial_(element_index) = this->node_coordinate_(element_index);
  }
}

template <typename AdjacencyElementTrait>
inline void AdjacencyElementMesh<AdjacencyElementTrait>::getAdjacencyElementInterfaceMesh(
    const Eigen::Matrix<Real, AdjacencyElementTrait::kDimension + 1, Eigen::Dynamic>& node_coordinate,
    const AdjacencyElementMeshSupplemental<AdjacencyElementTrait>& adjacency_element_mesh_supplemental,
    MeshPhysical& physical) {
  std::size_t max_tag;
  gmsh::model::mesh::getMaxElementTag(max_tag);
  const int entity_tag = gmsh::model::addDiscreteEntity(AdjacencyElementTrait::kDimension);
  std::vector<std::size_t> interface_gmsh_tag(2 * static_cast<Usize>(this->interface_number_));
  std::vector<std::size_t> interface_node_tag(
      2 * static_cast<Usize>(this->interface_number_ * AdjacencyElementTrait::kAllNodeNumber));
  for (Isize i = 0; i < this->interface_number_; i++) {
    const PerAdjacencyElementInformation<AdjacencyElementTrait>& adjacency_element_information =
        adjacency_element_mesh_supplemental.information_map_.at(
            adjacency_element_mesh_supplemental.interface_tag_[static_cast<Usize>(i)]);
    for (Usize parent = 0; parent < 2; parent++) {
      const bool is_static =
          adjacency_element_information.parent_interior_condition_type_[parent] == InteriorConditionEnum::Static;
      const Isize interface_local_index = i + (is_static ? 0 : this->interface_number_);
      const Isize element_index = this->interior_number_ + this->boundary_number_ + interface_local_index;
      this->gmsh_tag_(element_index) =
          static_cast<Isize>(max_tag) + i + 1 + static_cast<Isize>(parent) * this->interface_number_;
      interface_gmsh_tag[static_cast<Usize>(interface_local_index)] =
          static_cast<std::size_t>(this->gmsh_tag_(element_index));
      this->boundary_condition_type_(element_index) =
          is_static ? BoundaryConditionEnum::InterfaceStatic : BoundaryConditionEnum::InterfaceRotate;
      const std::array<Isize, AdjacencyElementTrait::kAllNodeNumber>& parent_node_tag =
          parent == 0 ? adjacency_element_information.node_tag_ : adjacency_element_information.right_node_tag_;
      for (Isize j = 0; j < AdjacencyElementTrait::kAllNodeNumber; j++) {
        const Isize node_tag = parent_node_tag[static_cast<Usize>(j)];
        this->node_tag_(element_index)(j) = node_tag;
        this->node_coordinate_(element_index).col(j) = node_coordinate.col(node_tag - 1);
        interface_node_tag[static_cast<Usize>(interface_local_index * AdjacencyElementTrait::kAllNodeNumber + j)] =
            static_cast<std::size_t>(node_tag);
      }
      this->left_parent_(element_index) = {
          .index_ = physical.gmsh_tag_to_element_physical_information_
                        .at(adjacency_element_information.parent_gmsh_tag_[parent])
                        .element_index_,
          .adjacency_sequence_ = adjacency_element_information.adjacency_sequence_[parent],
          .gmsh_type_ = adjacency_element_information.parent_gmsh_type_[parent]};
      this->node_coordinate_initial_(element_index) = this->node_coordinate_(element_index);
    }
  }
  gmsh::model::mesh::addElementsByType(entity_tag, AdjacencyElementTrait::kGmshTypeNumber, interface_gmsh_tag,
                                       interface_node_tag);
}

template <typename AdjacencyElementTrait>
template <MeshModelEnum MeshModelType>
inline void AdjacencyElementMesh<AdjacencyElementTrait>::getAdjacencyElementMesh(
    const Eigen::Matrix<Real, AdjacencyElementTrait::kDimension + 1, Eigen::Dynamic>& node_coordinate,
    MeshPhysical& physical) {
  AdjacencyElementMeshSupplemental<AdjacencyElementTrait> adjacency_element_mesh_supplemental;
  adjacency_element_mesh_supplemental.template getAdjacencyElementMeshSupplemental<MeshModelType>(physical);
  adjacency_element_mesh_supplemental.sortAdjacencyElementTag(physical);
  this->interface_number_ = static_cast<Isize>(adjacency_element_mesh_supplemental.interface_tag_.size());
  this->interior_static_number_ = static_cast<Isize>(adjacency_element_mesh_supplemental.interior_static_tag_.size());
  this->boundary_static_number_ = static_cast<Isize>(adjacency_element_mesh_supplemental.boundary_static_tag_.size());
  this->interior_rotate_number_ = static_cast<Isize>(adjacency_element_mesh_supplemental.interior_rotate_tag_.size());
  this->boundary_rotate_number_ = static_cast<Isize>(adjacency_element_mesh_supplemental.boundary_rotate_tag_.size());
  this->rotate_number_ = this->interior_rotate_number_ + this->boundary_rotate_number_ + this->interface_number_;
  this->interior_number_ = this->interior_static_number_ + this->interior_rotate_number_;
  this->boundary_number_ = this->boundary_static_number_ + this->boundary_rotate_number_;
  this->number_ = this->interior_number_ + this->boundary_number_ + 2 * this->interface_number_;
  this->gmsh_tag_.resize(this->number_);
  this->gmsh_physical_index_.resize(this->number_);
  this->node_tag_.resize(this->number_);
  this->jacobian_determinant_multiply_weight_.resize(this->number_);
  this->node_coordinate_.resize(this->number_);
  this->quadrature_node_coordinate_.resize(this->number_);
  this->adjacency_right_rotation_.resize(this->number_);
  this->boundary_condition_type_.resize(this->number_);
  this->left_parent_.resize(this->number_);
  this->right_parent_.resize(this->number_);
  this->normal_vector_.resize(this->number_);
  this->node_coordinate_initial_.resize(this->number_);
  this->quadrature_node_coordinate_initial_.resize(this->rotate_number_);
  this->normal_vector_initial_.resize(this->rotate_number_);
  this->interface_opposite_element_index_.resize(2 * this->interface_number_);
  this->interface_basis_function_.resize(2 * this->interface_number_);
  this->center_node_coordinate_.resize(2 * this->interface_number_);
  this->vertical_vector_.resize(2 * this->interface_number_);
  this->edge_normal_vector_.resize(2 * this->interface_number_);
  this->getAdjacencyElementInteriorMesh(node_coordinate, adjacency_element_mesh_supplemental, physical);
  this->getAdjacencyElementBoundaryMesh(node_coordinate, adjacency_element_mesh_supplemental, physical);
  this->getAdjacencyElementInterfaceMesh(node_coordinate, adjacency_element_mesh_supplemental, physical);
  this->computeAdjacencyElementQuadratureNodeCoordinate();
  this->computeAdjacencyElementJacobianDeterminant();
  this->computeAdjacencyElementNormalVector();
  this->computeAdjacencyElementInterfaceSelectionGeometry();
}

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_ELEMENT_CPP_
