#[[
# @file CMakeLists.txt
# @brief The main cmake file for SubrosaDG Project.
#
# @author Yufei.Liu, Calm.Liu@outlook.com | Chenyu.Bao, bcynuaa@163.com
# @date 2022-11-01
#
# @version 0.0.1
# @copyright Copyright (c) 2022 - 2022 by SubrosaDG developers
#]]

cmake_minimum_required(VERSION 3.24)

# set option to build different target
option(SUBROSA_DG_BUILD_ALL "Build all artifacts" OFF)
option(SUBROSA_DG_BUILD_EXAMPLES "Build SubrosaDG example cases" OFF)
option(SUBROSA_DG_BUILD_TESTS "Build SubrosaDG tests" OFF)
option(SUBROSA_DG_BUILD_DOCS "Build SubrosaDG document" OFF)

# set option for floating point precision
option(SUBROSA_DG_SINGLE_PRECISION "Build SubrosaDG with float" OFF)

# set option for different compilation
option(SUBROSA_DG_WITH_OPENMP "Build SubrosaDG with OpenMP support" ON)
option(SUBROSA_DG_WITH_MPI "Build SubrosaDG with MPI support" OFF)

# set vcpkg feature tests
if(SUBROSA_DG_BUILD_TESTS OR SUBROSA_DG_BUILD_ALL)
    list(APPEND VCPKG_MANIFEST_FEATURES "tests")
endif()

# set vcpkg feature mpi
if(SUBROSA_DG_WITH_MPI)
    list(APPEND VCPKG_MANIFEST_FEATURES "mpi")
endif()

# set project
project(subrosa_dg LANGUAGES C CXX VERSION ${SUBROSA_DG_VERSION} DESCRIPTION "SubrosaDG")

# include feature output cmakefile
include(FeatureSummary)

# add cmake module path
include(${PROJECT_SOURCE_DIR}/cmake/files.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/utils.cmake)
list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

# add vcpkg cmake
set(VCPKG_TARGET_TRIPLET "x64-linux")
include($ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake)

# extract version from version.h
subrosa_dg_extract_version()
message(STATUS "Build subrosa_dg: ${SUBROSA_DG_VERSION}")

# set compilation option for develop
if(DEVELOP_COMPILER)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Choose Release or Debug" FORCE)
else()
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose Release or Debug" FORCE)
endif()
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")

# use clang-tidy to check file
if(DEVELOP_COMPILER)
    find_program(CLANG_TIDY "clang-tidy")
    if(CLANG_TIDY)
        set(CMAKE_C_CLANG_TIDY ${CLANG_TIDY})
        set(CMAKE_CXX_CLANG_TIDY ${CLANG_TIDY})
        message(STATUS "Enable clang-tidy in ${CLANG_TIDY}")
    endif()
endif()

# use clang-format to check file
if(DEVELOP_COMPILER)
    find_program(CLANG_FORMAT "clang-format")
    if(CLANG_FORMAT)
        include(${PROJECT_SOURCE_DIR}/cmake/clang-format.cmake)
        message(STATUS "Enable clang-format in ${CLANG_FORMAT}")
    endif()
endif()

# use clangd for intellisense
find_program(CLANGD "clangd")
if(CLANGD)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    message(STATUS "Enable clangd in ${CLANGD}")
endif()

# use ccache to speed up compilation
find_program(CCACHE "ccache")
if(CCACHE)
    set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE})
    set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE})
    message(STATUS "Enable ccache in ${CCACHE}")
endif()

# set output path
set(CMAKE_INCLUDE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/include)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/libs)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/libs)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# set library compiler variable
set(SUBROSA_DG_INCLUDE_DIRS)
set(SUBROSA_DG_LINK_LIBRARIES)
set(SUBROSA_DG_COMPILE_OPTIONS)
set(SUBROSA_DG_COMPILE_FEATURES)
set(SUBROSA_DG_COMPILE_DEFINITIONS)

# set library and add compile option
add_library(${PROJECT_NAME} SHARED ${SUBROSA_DG_SOURCES})
add_library(lib::subrosa_dg ALIAS ${PROJECT_NAME})
set_target_properties(${PROJECT_NAME} PROPERTIES VERSION ${SUBROSA_DG_LIB_VERSION}
    SOVERSION ${SUBROSA_DG_VERSION_MAJOR})

# open color compiler information
set(CMAKE_COLOR_DIAGNOSTICS ON)

# set c and cxx standard
list(APPEND SUBROSA_DG_COMPILE_FEATURES c_std_17 cxx_std_20)
set_target_properties(${PROJECT_NAME} PROPERTIES C_EXTENSIONS OFF)
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_EXTENSIONS OFF)

# check for interprocedural optimization
if(NOT DEVELOP_COMPILER)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT result)
    if(result)
        set_target_properties(${PROJECT_NAME} PROPERTIES INTERPROCEDURAL_OPTIMIZATION TRUE)
        message(STATUS "Enable interprocedural optimization")
    endif()
endif()

# set cxx compilation option
string(APPEND SUBROSA_DG_CXX_FLAGS "-mfma -Wno-narrowing")
# string(APPEND SUBROSA_DG_CXX_WARNING_FLAGS "-Wall -Wshadow -Wextra -pedantic-errors")
# string(APPEND SUBROSA_DG_CXX_FLAGS_DEBUG "${SUBROSA_DG_CXX_FLAGS} ${SUBROSA_DG_CXX_WARNING_FLAGS} \
#     -O0 -g")
# string(APPEND SUBROSA_DG_CXX_FLAGS_DEBUG "${SUBROSA_DG_CXX_FLAGS} \
#     -Wshadow -Wall -Wextra -pedantic-errors -Wsign-conversion -Wconversion -O0")
string(APPEND SUBROSA_DG_CXX_FLAGS_DEBUG "${SUBROSA_DG_CXX_FLAGS} -O0")
string(APPEND SUBROSA_DG_CXX_FLAGS_RELEASE "${SUBROSA_DG_CXX_FLAGS} -O3 -DNDEBUG -march=native")
set(SUBROSA_DG_FLAGS "$<$<CONFIG:Debug>:${SUBROSA_DG_CXX_FLAGS_DEBUG}> \
    $<$<CONFIG:Release>:${SUBROSA_DG_CXX_FLAGS_RELEASE}>")
string(REPLACE " " ";" SUBROSA_DG_FLAGS ${SUBROSA_DG_FLAGS})

# create and include the cmake header
configure_file(${PROJECT_SOURCE_DIR}/cmake/cmake.h.in ${CMAKE_INCLUDE_OUTPUT_DIRECTORY}/cmake.h @ONLY)
list(APPEND SUBROSA_DG_INCLUDE_DIRS ${CMAKE_INCLUDE_OUTPUT_DIRECTORY})

# add include directory and compiler flags
list(APPEND SUBROSA_DG_INCLUDE_DIRS ${PROJECT_SOURCE_DIR}/include)
list(APPEND SUBROSA_DG_COMPILE_OPTIONS ${SUBROSA_DG_FLAGS})

# enable mutilthread support
set(CMAKE_THREAD_LIBS_INIT "-lpthread")
set(CMAKE_HAVE_THREADS_LIBRARY 1)
set(CMAKE_USE_WIN32_THREADS_INIT 0)
set(CMAKE_USE_PTHREADS_INIT 1)
set(THREADS_PREFER_PTHREAD_FLAG ON)

# find progressbar
find_path(PROGRESSBAR_DIR progressbar.hpp PATHS ${PROJECT_SOURCE_DIR}/libs/ProgressBar)
list(APPEND SUBROSA_DG_INCLUDE_DIRS ${PROGRESSBAR_DIR})

# find libconfig
find_path(LIBCONFIG_DIR libconfig.h++)
find_library(LIBCONFIG_LIBRARY NAMES libconfig)
list(APPEND SUBROSA_DG_INCLUDE_DIRS ${LIBCONFIG_DIR})
list(APPEND SUBROSA_DG_LINK_LIBRARIES ${LIBCONFIG_LIBRARY})

# find fmt
find_package(fmt CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES fmt::fmt)

# find spdlog
find_package(spdlog CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES spdlog::spdlog spdlog::spdlog_header_only)

# find eigen3
find_package(Eigen3 CONFIG REQUIRED)
list(APPEND SUBROSA_DG_LINK_LIBRARIES Eigen3::Eigen)

# find hdf5
# if(SUBROSA_DG_WITH_MPI)
#     set(HDF5_PREFER_PARALLEL TRUE)
# endif()
# set(HDF5_USE_STATIC_LIBRARIES ON)
# include(FindHDF5)
# find_package(HDF5 COMPONENTS C REQUIRED)
# list(APPEND SUBROSA_DG_LINK_LIBRARIES hdf5::hdf5-static)
# if(SUBROSA_DG_WITH_MPI)
#     list(APPEND SUBROSA_DG_COMPILE_DEFINITIONS H5_HAVE_PARALLEL)
# endif()

# find cgns and enable hdf5
# find_path(CGNS_DIR cgnslib.h)
# find_library(CGNS_LIBRARY NAMES cgns)
# list(APPEND SUBROSA_DG_INCLUDE_DIRS ${CGNS_DIR})
# list(APPEND SUBROSA_DG_LINK_LIBRARIES ${CGNS_LIBRARY})

# set for openmp
if(SUBROSA_DG_WITH_OPENMP)
    find_package(OpenMP REQUIRED)
    list(APPEND SUBROSA_DG_LINK_LIBRARIES OpenMP::OpenMP_C OpenMP::OpenMP_CXX)
endif()

# set for mpi
if(SUBROSA_DG_WITH_MPI)
    find_package(MPI REQUIRED)
    list(APPEND SUBROSA_DG_LINK_LIBRARIES MPI::MPI_C MPI::MPI_CXX)
endif()

# set compilation definitions
foreach(SUBROSA_DG_OPTION IN ITEMS
        SUBROSA_DG_SINGLE_PRECISION
        SUBROSA_DG_WITH_OPENMP
        SUBROSA_DG_WITH_MPI)
    if(${SUBROSA_DG_OPTION})
        list(APPEND SUBROSA_DG_COMPILE_DEFINITIONS ${SUBROSA_DG_OPTION})
    endif()
endforeach()

# set library compiler option
target_include_directories(${PROJECT_NAME} PUBLIC ${SUBROSA_DG_INCLUDE_DIRS})
target_link_libraries(${PROJECT_NAME} ${SUBROSA_DG_LINK_LIBRARIES})
target_compile_options(${PROJECT_NAME} PUBLIC ${SUBROSA_DG_COMPILE_OPTIONS})
target_compile_features(${PROJECT_NAME} PUBLIC ${SUBROSA_DG_COMPILE_FEATURES})
target_compile_definitions(${PROJECT_NAME} PUBLIC ${SUBROSA_DG_COMPILE_DEFINITIONS})

# show features and save to file
if(CMAKE_PROJECT_NAME STREQUAL PROJECT_NAME)
    feature_summary(WHAT ENABLED_FEATURES DISABLED_FEATURES PACKAGES_FOUND)
    feature_summary(FILENAME ${CMAKE_CURRENT_BINARY_DIR}/features.log WHAT ALL)
endif()

# TODO: use install and XXXXConfig.cmake to link

# ALLCI = ALLExamples + AllTests
add_custom_target(AllCI)

# build examples
if(SUBROSA_DG_BUILD_EXAMPLES OR SUBROSA_DG_BUILD_ALL)
    add_subdirectory(examples)
    message(STATUS "Generating examples")
endif()

# build tests
if(SUBROSA_DG_BUILD_TESTS OR SUBROSA_DG_BUILD_ALL)
    enable_testing()
    add_subdirectory(tests)
    message(STATUS "Generating tests")
endif()

# build document
if(SUBROSA_DG_BUILD_DOCS OR SUBROSA_DG_BUILD_ALL)
    find_package(Doxygen REQUIRED)
    if(DOXYGEN_FOUND)
        include(cmake/Doxygen.cmake)
        message(STATUS "Generating document")
    else()
        message(FATAL_ERROR "Doxygen not found. Please install doxygen.")
    endif()
endif()
