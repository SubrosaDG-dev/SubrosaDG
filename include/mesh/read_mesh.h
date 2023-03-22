/**
 * @file read_mesh.h
 * @brief This head file to read mesh.
 *
 * @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
 * @date 2022-11-02
 *
 * @version 0.1.0
 * @copyright Copyright (c) 2022 - 2023 by SubrosaDG developers
 */

#ifndef SUBROSA_DG_READ_MESH_H_
#define SUBROSA_DG_READ_MESH_H_

#include <cgnslib.h>

#include <Eigen/Dense>
#include <array>
#include <filesystem>
#include <memory>
#include <vector>

#include "mesh/mesh_structure.h"

namespace SubrosaDG {

inline constexpr cgsize_t kIndex1 = 1;

void openCgnsFile(MeshStructure* mesh, const std::filesystem::path& meshfile);

void readBasicData(MeshStructure* mesh);

void readBaseNode(MeshStructure* mesh);

void readZone(MeshStructure* mesh);

void readCoord(MeshStructure* mesh);

void readZoneBC(MeshStructure* mesh);

void readElement(MeshStructure* mesh);

void readFamily(MeshStructure* mesh);

}  // namespace SubrosaDG

#endif  // SUBROSA_DG_READ_TRI_MESH_H_
