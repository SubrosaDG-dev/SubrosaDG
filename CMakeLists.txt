#[[
# @file CMakeLists.txt
# @brief The main cmake file for SubrosaDG Project.
#
# @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
# @date 2022-11-01
#
# @version 0.1.0
# @copyright Copyright (c) 2022 - 2026 by SubrosaDG developers. All rights reserved.
# SubrosaDG is free software and is distributed under the MIT license.
#]]

cmake_minimum_required(VERSION 3.30)

# add cmake module path
include(${CMAKE_CURRENT_LIST_DIR}/cmake/DeviceSharedMemory.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/GlobFiles.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/Utils.cmake)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR}/cmake)

# get git revision
include(GetGitRevisionDescription)
get_git_head_revision(GIT_REFSPEC GIT_SHA1)
string(SUBSTRING ${GIT_SHA1} 0 8 SHORT_SHA1)
git_local_changes(GIT_CHANGE)

# extract version from version.h and set version string
subrosa_dg_extract_version()
set(SUBROSA_DG_VERSION_STRING "${SUBROSA_DG_VERSION} - ${SHORT_SHA1} - ${GIT_CHANGE}")

# set build and floating-point options
option(SUBROSA_DG_DEVELOP "Build SubrosaDG in Develop" OFF)
option(SUBROSA_DG_SINGLE_PRECISION "Use single precision for SubrosaDG" OFF)
option(SUBROSA_DG_GPU_FAST_MATH "Enable fast math for GPU kernels in Release builds" OFF)

# set option for gpu vendor
option(SUBROSA_DG_SYCL "Build SubrosaDG with SYCL" OFF)
option(SUBROSA_DG_CUDA "Build SubrosaDG with CUDA" OFF)
option(SUBROSA_DG_ROCM "Build SubrosaDG with ROCm" OFF)
option(SUBROSA_DG_GPU "Build SubrosaDG with GPU support" OFF)

# open device support if any gpu vendor option is on
if(SUBROSA_DG_SYCL OR SUBROSA_DG_CUDA OR SUBROSA_DG_ROCM OR SUBROSA_DG_GPU)
    set(SUBROSA_DG_GPU ON)
endif()

# set option to build different target
option(SUBROSA_DG_BUILD_EXAMPLES "Build SubrosaDG example cases" OFF)
option(SUBROSA_DG_BUILD_DOCS "Build SubrosaDG document" OFF)

# check supported Linux distributions
cmake_host_system_information(RESULT DISTRO_ID QUERY DISTRIB_ID)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL Linux AND NOT (DISTRO_ID STREQUAL ubuntu OR DISTRO_ID STREQUAL fedora))
    message(FATAL_ERROR "SubrosaDG requires Ubuntu or Fedora to compile on Linux.")
endif()

# message error if build in source dir
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds not allowed. Please make a new directory (called a build directory) and run \
            CMake from there.")
endif()

# set compiler and vcpkg triplets
if(CMAKE_HOST_SYSTEM_NAME STREQUAL Linux)
    set(COMPILER_PATH /opt/intel/oneapi/compiler/latest/bin/compiler)
    set(CMAKE_CXX_COMPILER /opt/intel/oneapi/compiler/latest/bin/icpx)
    set(VCPKG_HOST_TRIPLET x64-linux-static)
    set(VCPKG_TARGET_TRIPLET x64-linux-static)
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL Darwin)
    set(COMPILER_PATH /opt/homebrew/opt/llvm/bin)
    set(CMAKE_CXX_COMPILER /opt/homebrew/opt/llvm/bin/clang++)
    set(VCPKG_HOST_TRIPLET arm64-osx-static)
    set(VCPKG_TARGET_TRIPLET arm64-osx-static)
endif()

# set project
project(subrosa_dg LANGUAGES CXX VERSION ${SUBROSA_DG_VERSION} DESCRIPTION "SubrosaDG")

# message build version
message(STATUS "Build SubrosaDG: ${SUBROSA_DG_VERSION_STRING}")

# message build type
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")

# query the system cores number
cmake_host_system_information(RESULT NUMBER_OF_PHYSICAL_CORES QUERY NUMBER_OF_PHYSICAL_CORES)

# set cxx standard for all target
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# use lld to link
set(CMAKE_LINKER_TYPE LLD)
set(CMAKE_CXX_USING_LINKER_LLD -fuse-ld=lld)

# set cmake output verbose on
set(CMAKE_VERBOSE_MAKEFILE ON CACHE BOOL "cmake --verbose on" FORCE)

# create .gdbinit and .lldbinit file
configure_file(${PROJECT_SOURCE_DIR}/cmake/debuginit/.gdbinit.in
    ${PROJECT_SOURCE_DIR}/utils/gdb-pretty-print/.gdbinit @ONLY)

# use clangd for intellisense
find_program(CLANGD NAMES clangd PATHS ${COMPILER_PATH} NO_DEFAULT_PATH)
if(NOT CLANGD)
    set(CLANGD clangd)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "Generate compile commands" FORCE)
message(STATUS "Use clangd from ${CLANGD}")

# create vscode launch.json and settings.json
file(MAKE_DIRECTORY ${PROJECT_SOURCE_DIR}/.vscode)
configure_file(${PROJECT_SOURCE_DIR}/utils/vscode-setting/launch.json.in
    ${PROJECT_SOURCE_DIR}/.vscode/launch.json @ONLY)
configure_file(${PROJECT_SOURCE_DIR}/utils/vscode-setting/settings.json.in
    ${PROJECT_SOURCE_DIR}/.vscode/settings.json @ONLY)

# use iwyu to check header includes
find_program(IWYU NAMES include-what-you-use iwyu)
find_program(IWYU_TOOL NAMES iwyu_tool.py)
find_program(IWYU_FIX_TOOL NAMES fix_includes.py)
if(IWYU AND IWYU_TOOL)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        include(${PROJECT_SOURCE_DIR}/cmake/Iwyu.cmake)
        message(STATUS "Enable IWYU in ${IWYU}")
    endif()
endif()

# use clang-tidy to check file
find_program(CLANG_TIDY NAMES clang-tidy PATHS ${COMPILER_PATH} NO_DEFAULT_PATH)
if(CLANG_TIDY AND SUBROSA_DG_DEVELOP)
    include(${PROJECT_SOURCE_DIR}/cmake/ClangTidy.cmake)
    message(STATUS "Enable clang-tidy in ${CLANG_TIDY}")
endif()

# use clang-format to format file
find_program(CLANG_FORMAT NAMES clang-format PATHS ${COMPILER_PATH} NO_DEFAULT_PATH)
include(${PROJECT_SOURCE_DIR}/cmake/ClangFormat.cmake)
message(STATUS "Enable clang-format in ${CLANG_FORMAT}")

# use ccache to speed up compilation
find_program(CCACHE NAMES ccache)
if(CCACHE)
    set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE})
    message(STATUS "Enable ccache in ${CCACHE}")
else()
    message(WARNING "ccache not found. Please install ccache.")
endif()

# set output path
set(CMAKE_INCLUDE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/include)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/libs)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/libs)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# set library compiler variable
set(SUBROSA_DG_INCLUDE_DIRS)
set(SUBROSA_DG_INCLUDE_SYSTEM_DIRS)
set(SUBROSA_DG_LINK_LIBRARIES)
set(SUBROSA_DG_LINK_OPTIONS)
set(SUBROSA_DG_COMPILE_OPTIONS)
set(SUBROSA_DG_COMPILE_DEFINITIONS)

# set library
add_library(${PROJECT_NAME} INTERFACE)
add_library(lib::${PROJECT_NAME} ALIAS ${PROJECT_NAME})

# set interprocedural optimization
if(NOT SUBROSA_DG_DEVELOP)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
endif()

# set compilation flags
set(SUBROSA_DG_DEBUG_FLAGS)
set(SUBROSA_DG_RELEASE_FLAGS)
set(SUBROSA_DG_DEVICE_FLAGS) # https://intel.github.io/llvm/UsersManual.html
set(SUBROSA_DG_FLAGS)

# add compilation flags
string(APPEND SUBROSA_DG_DEBUG_FLAGS "-Wall -Wshadow -Wextra -Wconversion -Wdocumentation -Wno-narrowing ")
string(APPEND SUBROSA_DG_RELEASE_FLAGS "-march=native ")

# GPU presets supply the architecture. Keep defaults for builds configured without a preset.
if(SUBROSA_DG_SYCL)
    set(SUBROSA_DG_DEVICE_FLAGS "-fsycl-targets=intel_gpu_${SUBROSA_DG_SYCL_ARCH} ")
elseif(SUBROSA_DG_CUDA)
    set(SUBROSA_DG_DEVICE_FLAGS "-fsycl-targets=nvidia_gpu_${SUBROSA_DG_CUDA_ARCH} ")
elseif(SUBROSA_DG_ROCM)
    set(SUBROSA_DG_DEVICE_FLAGS "-fsycl-targets=amd_gpu_${SUBROSA_DG_ROCM_ARCH} \
        --rocm-device-lib-path=/usr/lib64/rocm/llvm/lib/clang/20/amdgcn/bitcode ")
else()
    set(SUBROSA_DG_DEVICE_FLAGS "-fsycl-targets=spir64_x86_64 ")
endif()

# resolve per-work-group shared memory limit in bytes
resolve_device_max_shared_memory(DEVICE_MAX_SHARED_MEMORY_BYTES)
message(STATUS "Device max shared memory bytes: ${DEVICE_MAX_SHARED_MEMORY_BYTES}")

# add device flags
string(APPEND SUBROSA_DG_DEBUG_FLAGS ${SUBROSA_DG_DEVICE_FLAGS})
string(APPEND SUBROSA_DG_RELEASE_FLAGS ${SUBROSA_DG_DEVICE_FLAGS})

# set compile flags
set(SUBROSA_DG_FLAGS "$<$<CONFIG:Debug>:${SUBROSA_DG_DEBUG_FLAGS}> $<$<CONFIG:Release>:${SUBROSA_DG_RELEASE_FLAGS}> \
    -Wno-return-type")
string(REPLACE " " ";" SUBROSA_DG_FLAGS ${SUBROSA_DG_FLAGS})
list(APPEND SUBROSA_DG_COMPILE_OPTIONS ${SUBROSA_DG_FLAGS})
if(SUBROSA_DG_GPU_FAST_MATH AND (SUBROSA_DG_SYCL OR SUBROSA_DG_CUDA OR SUBROSA_DG_ROCM))
    # Keep NaN and infinity checks valid when enabling device-side fast math.
    list(APPEND SUBROSA_DG_COMPILE_OPTIONS
        "$<$<CONFIG:Release>:SHELL:-Xsycl-target-frontend -ffast-math -Xsycl-target-frontend -fno-finite-math-only>")
endif()

# set link options
string(REPLACE " " ";" SUBROSA_DG_DEVICE_FLAGS ${SUBROSA_DG_DEVICE_FLAGS})
list(APPEND SUBROSA_DG_LINK_OPTIONS ${SUBROSA_DG_DEVICE_FLAGS})

# create and include the cmake header
configure_file(${PROJECT_SOURCE_DIR}/cmake/source/Cmake.cpp.in ${CMAKE_INCLUDE_OUTPUT_DIRECTORY}/Cmake.cpp @ONLY)
list(APPEND SUBROSA_DG_INCLUDE_DIRS ${CMAKE_INCLUDE_OUTPUT_DIRECTORY})

# create and include the SubrosaDG header
configure_file(${PROJECT_SOURCE_DIR}/cmake/source/SubrosaDG.cpp.in ${SUBROSA_DG_SOURCES_DIR}/SubrosaDG.cpp @ONLY)

# add include directory
list(APPEND SUBROSA_DG_INCLUDE_DIRS ${PROJECT_SOURCE_DIR}/src)

# find sycl
if(CMAKE_HOST_SYSTEM_NAME STREQUAL Linux)
    find_package(IntelSYCL CONFIG REQUIRED PATHS /opt/intel/oneapi/compiler/latest/lib/cmake/IntelSYCL)
    list(APPEND SUBROSA_DG_LINK_LIBRARIES IntelSYCL::SYCL_CXX)
endif()

# find eigen3
find_package(Eigen3 CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES Eigen3::Eigen)

# find fmt
find_package(fmt CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES fmt::fmt)

# find gmsh
find_package(gmsh CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES gmsh::lib)

# find lz4
find_package(lz4 CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES lz4::lz4)

# find magic_enum
find_package(magic_enum CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES magic_enum::magic_enum)

# find nlohmann_json
find_package(nlohmann_json CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES nlohmann_json::nlohmann_json)

# find zstd
find_package(zstd CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES zstd::libzstd)

# find tbb
if(CMAKE_HOST_SYSTEM_NAME STREQUAL Linux)
    find_package(TBB CONFIG REQUIRED PATHS /opt/intel/oneapi/tbb/latest/lib/cmake/tbb)
    list(APPEND SUBROSA_DG_LINK_LIBRARIES TBB::tbb)
endif()

# set compilation definitions
foreach(SUBROSA_DG_OPTION IN ITEMS
    SUBROSA_DG_DEVELOP
    SUBROSA_DG_SINGLE_PRECISION
    SUBROSA_DG_GPU)
    if(${SUBROSA_DG_OPTION})
        list(APPEND SUBROSA_DG_COMPILE_DEFINITIONS ${SUBROSA_DG_OPTION})
        message(STATUS "Option: ${SUBROSA_DG_OPTION}: ON")
    else()
        message(STATUS "Option: ${SUBROSA_DG_OPTION}: OFF")
    endif()
endforeach()

# set library compiler option
target_include_directories(${PROJECT_NAME} INTERFACE ${SUBROSA_DG_INCLUDE_DIRS})
target_include_directories(${PROJECT_NAME} SYSTEM INTERFACE ${SUBROSA_DG_INCLUDE_SYSTEM_DIRS})
target_link_libraries(${PROJECT_NAME} INTERFACE ${SUBROSA_DG_LINK_LIBRARIES})
target_link_options(${PROJECT_NAME} INTERFACE ${SUBROSA_DG_LINK_OPTIONS})
target_compile_options(${PROJECT_NAME} INTERFACE ${SUBROSA_DG_COMPILE_OPTIONS})
target_compile_definitions(${PROJECT_NAME} INTERFACE ${SUBROSA_DG_COMPILE_DEFINITIONS})

# message the compile definitions
list(GET SUBROSA_DG_DEVICE_FLAGS 0 SUBROSA_DG_DEVICE_FLAGS)
message(STATUS "SYCL Target: ${SUBROSA_DG_DEVICE_FLAGS}")

# TODO: use cmake install and XXXXConfig.cmake to link

# modify the compile definitions to string for doxygen
string(REPLACE ";" " " SUBROSA_DG_COMPILE_DEFINITIONS "${SUBROSA_DG_COMPILE_DEFINITIONS}")

# add develop target
if(SUBROSA_DG_DEVELOP)
    add_executable(develop ${SUBROSA_DG_DEVELOP_SOURCES})
    target_link_libraries(develop lib::subrosa_dg)
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/out/develop)
endif()

# build examples
if(SUBROSA_DG_BUILD_EXAMPLES)
    add_subdirectory(examples)
    message(STATUS "Generating examples")
endif()

# build documents
if(SUBROSA_DG_BUILD_DOCS)
    find_package(Doxygen QUIET COMPONENTS dot)
    if(Doxygen_FOUND)
        include(cmake/Doxygen.cmake)
        message(STATUS "Found Doxygen: ${DOXYGEN_VERSION}")
        message(STATUS "Generating documents")
    else()
        message(WARNING "Doxygen or Graphviz dot not found. Skipping API documentation.")
    endif()
    find_package(LATEX QUIET COMPONENTS XELATEX BIBTEX)
    if(LATEX_XELATEX_FOUND AND LATEX_BIBTEX_FOUND)
        add_subdirectory(docs)
        message_tool_version(XeLaTeX "${XELATEX_COMPILER}")
        message_tool_version(BibTeX "${BIBTEX_COMPILER}")
    else()
        message(WARNING "XeLaTeX or BibTeX not found. Skipping development notes.")
    endif()
endif()
