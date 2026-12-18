# Architecture

Software architecture overview of SubrosaDG.

- For build presets, validation workflows, and coding conventions, see `AGENTS.md`.
- For governing equations, DG discretization, per-element matrix dimensions, and SYCL GPU Roofline analysis, see `docs/develop-note/develop-note.tex`.

## 1. Header-Only Unity Build and Compile-Time Wiring

SubrosaDG is structured as a CMake `INTERFACE` library (`subrosa_dg` / `lib::subrosa_dg`) targeting C++23. Most files under `src/` use a `.cpp` extension with include guards and are included as headers into a single translation unit per executable (`examples/*.cpp` or `utils/develop.cpp`).

- **Generated umbrella headers**: CMake generates `build/include/Cmake.cpp` (from `cmake/source/Cmake.cpp.in`) and `src/SubrosaDG.cpp` (from `cmake/source/SubrosaDG.cpp.in` and `cmake/GlobFiles.cmake`), which pulls in every `src/*/*.cpp` file. Never edit generated headers directly.
- **Example translation-unit contract**: Each case in `examples/*.cpp` follows a three-stage order:
  1. Define `SubrosaDG::PhysicalModelData` **before** `#include "SubrosaDG.cpp"` (forward-declared in `src/Solver/PhysicalModel.cpp`) to inject compile-time thermodynamic/transport/EOS constants.
  2. `#include "SubrosaDG.cpp"` and define the `SimulationControl` type alias.
  3. Define out-of-line user hooks for `InitialCondition<SimulationControl>::computePrimitiveFromCoordinate` and `BoundaryCondition<SimulationControl>::computePrimitiveFromCoordinate` (plus `BoundaryConditionDevice<SimulationControl>::computePrimitiveFromCoordinate` when running `BoundaryTimeEnum::TimeVarying` on GPU), together with `generateMesh` / `generateGeometry` and `main()`.
- **Global compile-time macros** (configured in `CMakeLists.txt`):
  - `SUBROSA_DG_GPU`: enables the SYCL device backend (`MeshDevice`, `SourceTermDevice`, `SolverDevice`) via Intel (`SUBROSA_DG_SYCL`), NVIDIA (`SUBROSA_DG_CUDA`), or AMD (`SUBROSA_DG_ROCM`) targets.
  - `SUBROSA_DG_SINGLE_PRECISION`: switches `SubrosaDG::Real` from `double` to `float`.
  - `SUBROSA_DG_DEVELOP`: forces single-threaded oneTBB/Gmsh, selects the CPU SYCL device, and sets `error_output_interval_ = 1` (instead of `10`).

## 2. Layered Module Map

```text
examples/*.cpp  (PhysicalModelData + SimulationControl + user IC/BC hooks + main)
       │
       ▼
src/Utils/SystemControl.cpp  (System<SimulationControl> top-level orchestrator)
       │
       ├──► src/View/    CommandLine (TUI / Agent JSONL), RawBinary (.zst), ViewSolver, Paraview (.vtu)
       ├──► src/Solver/  SimulationControl, PhysicalModel, VariableConvertor, IC/BC,
       │                 ConvectiveFlux, ViscousFlux, SourceTerm, SolveControl,
       │                 SpatialDiscrete, RotatingInterface, TimeIntegration
       ├──► src/Mesh/    Polynomial, Quadrature, BasisFunction, Element, Geometry,
       │                 InterfaceGeometry, ReadControl (Mesh / MeshDevice)
       └──► src/Utils/   BasicDataType, Enum, Concept, Constant (sycl::queue), Environment,
                         MatrixDevice, WorkGroup, Transformation (rotations + AoS↔AoSoA/face-contiguous transfer)
```

- **`src/Utils/`**: Scalar/index aliases (`Real`, `Isize`, `Usize`, `static_for`), domain enums (`Enum.cpp`), C++23 concepts (`Concept.cpp`), constants and the global in-order `sycl::queue` (`Constant.cpp`), Gmsh/oneTBB RAII setup (`Environment.cpp`), SYCL USM containers/views (`MatrixDevice.cpp`), GPU work-group geometry (`WorkGroup.cpp`), rigid rotations and Host↔Device AoS/AoSoA/face-contiguous transfers (`Transformation.cpp`), and the `System<SimulationControl>` facade (`SystemControl.cpp`).
- **`src/Mesh/`**: Reference polynomials and Gaussian quadrature (`Polynomial.cpp`, `Quadrature.cpp`), nodal Lagrange volume/face basis matrices (`BasisFunction.cpp`), Gmsh extraction and face/periodic topology reconstruction (`Element.cpp`, `ReadControl.cpp`), isoparametric Jacobians and local inverse mass matrices (`Geometry.cpp`), and sliding-interface inverse isoparametric maps and angular-envelope caches (`InterfaceGeometry.cpp`).
- **`src/Solver/`**: Compile-time policy types and element traits (`SimulationControl.cpp`), equation-of-state/thermodynamic/transport models (`PhysicalModel.cpp`), conserved/computational/primitive state and flux converters (`VariableConvertor.cpp`), IC/BC evaluation (`InitialCondition.cpp`, `BoundaryCondition.cpp`), numerical fluxes and source terms (`ConvectiveFlux.cpp`, `ViscousFlux.cpp`, `SourceTerm.cpp`), element-bucketed solver containers (`SolveControl.cpp`), volume/face DG kernels (`SpatialDiscrete.cpp`), ALE mesh rotation and sliding-interface exchange (`RotatingInterface.cpp`), and explicit RK time stepping, CFL calculation, and residual reductions (`TimeIntegration.cpp`). `TurbulenceModel.cpp` is currently an empty placeholder.
- **`src/View/`**: Terminal UI and structured Agent JSON Lines reporter (`CommandLine.cpp`, `TerminalCanvas.cpp`), asynchronous Zstandard checkpoint I/O (`RawBinary.cpp`), derived-field and wall-force evaluation (`ViewSolver.cpp`), and native LZ4-compressed arbitrary-order VTK Lagrange `.vtu` output (`IOControl.cpp`, `Paraview.cpp`).

## 3. Compile-Time Policy and Hybrid-Mesh Design

All physical, numerical, and geometric choices are fixed at compile time via `SimulationControl<SolveControl<...>, NumericalControl<...>, EquationVariable>` (`src/Solver/SimulationControl.cpp`):

- **`SolveControl`**: `DimensionEnum` (`D1`–`D3`), `PolynomialOrderEnum` (`P1`–`P5`), `BoundaryTimeEnum` (`Steady`, `TimeVarying`), `SourceTermEnum` (`None`, `Boussinesq`).
- **`NumericalControl`**: `MeshModelEnum` (homogeneous or hybrid element sets), `InitialConditionEnum` (`Function`, `LastStep`, `LowOrder`), `TimeIntegrationEnum` (`ForwardEuler`, `HeunRK2`, `SSPRK3`).
- **`EquationVariable`**: `CompressibleEulerVariable`, `CompressibleNSVariable`, `IncompressibleEulerVariable`, `IncompressibleNSVariable`, or `CompressibleRANSVariable`, exposing `kEquationModel`, `kThermodynamicModel`, `kEquationOfState`, `kTransportModel`, `kConvectiveFlux`, and `kViscousFlux`.

To support hybrid meshes without virtual dispatch:

- `MeshData<SimulationControl, Dim>`, `MeshDataDevice`, `SolverData`, and `SolverDataDevice` (`src/Mesh/ReadControl.cpp`, `src/Solver/SolveControl.cpp`) specialize by spatial dimension and hold one typed container per possible volume and adjacency element shape (1D: line/point; 2D: triangle, quadrangle / line; 3D: tetrahedron, pyramid, hexahedron / triangle, quadrangle).
- Each container is parameterized by `VolumeElementTrait` or `AdjacencyElementTrait` (`src/Solver/SimulationControl.cpp`), providing compile-time node, basis, quadrature, and face counts.
- Generic routines iterate over only the active element types in `SimulationControl::kMeshModel` using `forEachVolumeElementType<SimulationControl>` and `forEachAdjacencyElementType<SimulationControl>` (`src/Solver/SimulationControl.cpp`), constrained by concepts in `src/Utils/Concept.cpp` and resolved through member pointers (`getVolumeElement`, `getAdjacencyElement`).

## 4. Simulation Lifecycle and Time-Step Pipeline

`System<SimulationControl>` (`src/Utils/SystemControl.cpp`) owns `Environment`, `CommandLine`, `Mesh`, `SourceTerm`, `TimeIntegration`, `Solver`, `View`, and—under `SUBROSA_DG_GPU`—`MeshDevice`, `SourceTermDevice`, and `SolverDevice`. Execution proceeds in four phases:

1. **Configuration**: `setMesh()` (read-only load of an existing `.msh`, generate-and-load via callback, or elevate a `LowOrder` mesh via Gmsh), optional `setRotation()` / `setSourceTerm()` / `addInitialCondition()`, `addVolumeCondition()`, `addBoundaryCondition()`, `setTimeIntegration()`, `setViewConfig()`, and `addViewVariable()`.
2. **`synchronize()`**: Extracts volume/adjacency elements, rebuilds face adjacency (including periodic pairing and 2D line / 3D quadrangle sliding-interface candidate caches), transfers `Mesh` → `MeshDevice` on GPU, and preloads `.zst` checkpoints for `LastStep`/`LowOrder` restarts.
3. **`solve()`**: Initializes host `Solver` buffers, projects or loads basis coefficients, applies initial rotation, computes global `delta_time` when unset (`0`), evaluates `Steady` boundary states on host, and transfers `SourceTerm` and `Solver` to device on GPU. Each iteration calls `Solver::stepSolver` or `SolverDevice::stepSolver` (`src/Solver/TimeIntegration.cpp`):
   - Saves the initial-stage basis coefficients and loops over `TimeIntegration::kStep` RK stages:
     1. `rotateMesh` — updates rotating-zone geometry and ALE mesh velocity.
     2. `updateBoundaryVariable` — evaluates exterior boundary states (only for `BoundaryTimeEnum::TimeVarying`).
     3. `updateInterfaceVariable` — interpolates donor states across non-conforming sliding interfaces.
     4. *(Navier–Stokes only, `IsNS`)* `computeVolumeGradientQuadrature` → `computeAdjacencyGradientQuadrature` → `updateGradientBasisFunctionCoefficient` → `updateInterfaceVariableGradient` (BR1/BR2 gradient lifting).
     5. `computeVolumeQuadrature` — evaluates volume convective/viscous fluxes and optional source term.
     6. `computeAdjacencyQuadrature` — evaluates interior, boundary, and interface surface fluxes.
     7. `updateBasisFunctionCoefficient` — applies the local inverse mass matrix and advances the RK stage.
   - At `error_output_interval_`, computes mean absolute residuals, updates `CommandLine` (`Tui` or `Agent` JSONL) and `error.txt`, and aborts nonzero if any residual is non-finite.
   - At `io_interval_`, transfers coefficients device → host (GPU) and asynchronously writes Zstandard checkpoints to `raw/<prefix>_<step>.zst`.
4. **`view()`**: Runs on host after `solve()` (or standalone from saved checkpoints), reading each `raw/*.zst` snapshot into `Solver`, evaluating derived flow fields and wall forces in `ViewSolver`, and writing arbitrary-order `.vtu` files under `vtu/` with parallel LZ4 block compression.

## 5. Host vs. Device (SYCL) Backend Boundary

Host and device implementations follow a strict **mirror pattern** inside the same source files:

- **Paired types**: `Mesh`/`MeshDevice`, `Solver`/`SolverDevice`, `SourceTerm`/`SourceTermDevice`, `BoundaryCondition`/`BoundaryConditionDevice`, `ConvectiveFlux`/`ConvectiveFluxDevice`, `ViscousFlux`/`ViscousFluxDevice`, `GradientFlux`/`GradientFluxDevice`, and the converter/flux helpers in `src/Solver/VariableConvertor.cpp`. `PhysicalModel` (`src/Solver/PhysicalModel.cpp`) is shared across both backends via `#ifdef __SYCL_DEVICE_ONLY__` math dispatch.
- **Memory layout and ownership**:
  - **Host**: Array-of-Structures (AoS) of fixed-size column-major Eigen matrices (`Eigen::Array<Eigen::Matrix<Real, R, C>, Eigen::Dynamic, 1>`), parallelized across elements with oneTBB (`EIGEN_DONT_PARALLELIZE` disables nested Eigen threading).
  - **Device**: Move-only RAII USM containers (`Device::UsmBuffer`, `Device::Matrix`, `Device::Array` in `src/Utils/MatrixDevice.cpp`, using 64-bit `std::size_t` element counts and byte sizes). Non-scalar `Device::Array<ScalarType, R, C>` buffers use a blocked Array-of-Structures-of-Arrays (**AoSoA**, `kAoSoABlockSize = 4`, padded to multiples of 4 with zeroed tail lanes) exposed as single-pointer `LayoutEnum::BlockedSoA` views with compile-time strides (`inner = 4`, `outer = 4 * R`); scalar `Device::Array<ScalarType>` stays linearly contiguous; and 32-byte sector-aligned face-contiguous USM buffers (`Device::FaceContiguousArray`) use `(element, face, component, q_local)` layout for adjacency quadrature fluxes, rank-1 gradient jump scalars, and per-element outward face normals. SYCL kernels capture lightweight, trivially copyable views (`Device::ArrayView`, `Device::MatrixView`, `Device::VectorView`, `Device::FaceContiguousArrayView`, `Device::FaceMatrixView`) by value. AoS ↔ AoSoA/linear/face-contiguous repacking is centralized in `Utils::transferToDevice` / `Utils::transferToHost` (`src/Utils/Transformation.cpp`).
  - **Unified gradient lifting storage**: On both Host and Device (`IsNS`), BR1 and BR2 fuse base and face-lifting assembly without allocating a separate `variable_volume_gradient_basis_function_coefficient_` (or BR1 face-gradient) buffer; BR2 stores pre-merged stabilized face gradients ($\mathbf{G}_E^{\mathrm{base}}|_{\mathcal{I}_f} + \eta_{E,f}\mathbf{r}_E^f|_{\mathcal{I}_f}$) in `variable_interface_gradient_basis_function_coefficient_` using precomputed per-face integer multipliers `br2_face_multiplier_` (allocated only for hybrid-mesh element types below the mesh maximum face count), so face-flux and sliding-interface readers consume `G_face` directly. On Host, `VolumeElementGradientSolver<..., None>` retains `variable_volume_gradient_basis_function_coefficient_` for Euler `Vorticity`, and `ViewSolver::stepView()` reconstructs unstabilized BR2 boundary gradients ($\mathbf{G}_E^{\mathrm{base}} + \mathbf{r}_E^f$) offline on boundary faces.
- **Execution invariants**:
  - Kernels execute on the single global in-order `sycl::queue` (`src/Utils/Constant.cpp`); `SolverDevice::stepSolver` enqueues steps asynchronously without an end-of-step `queue.wait()`, relying on host-read synchronizations (residual/checkpoint transfers) and a final `queue.wait()` at the end of `System::solve()`.
  - Volume and face kernels map multi-element 2D work-groups via `Device::ElementWorkGroup` / `VolumeWorkGroup` / `GradientWorkGroup` (`src/Utils/WorkGroup.cpp`) and bank-conflict-free `Device::SharedMatrix`. All volume work-groups align `ElementBlock = kAoSoABlockSize` (4) so no warp splits across two AoSoA blocks, while scaling `ThreadPerElement` with `N_p` and shared-memory usage (`kGradientBatchSharedMemoryBudget` uses target-derived 136 / 96 / 64 / 32 KiB tiers bounded by `kDeviceMaxSharedMemoryBytes`). Tail work-items (`!work_item.isValid()`) must still participate in every `work_item.barrier()`.

## 6. Extension Checklist

Solver features must preserve **Host and Device parity** unless explicitly scoped to one backend.

| Extension | Files to Update | Notes |
|---|---|---|
| **Convective flux** | `src/Utils/Enum.cpp`, `src/Solver/ConvectiveFlux.cpp` | Implement both `ConvectiveFlux` and `ConvectiveFluxDevice` (including ALE mesh velocity terms). |
| **Viscous flux** | `src/Utils/Enum.cpp`, `src/Solver/ViscousFlux.cpp`, `src/Solver/SolveControl.cpp`, `src/Solver/SpatialDiscrete.cpp`, `src/Solver/TimeIntegration.cpp` | Update `ViscousFlux`/`GradientFlux` (host & device) and gradient storage/lifting if layout differs from BR1/BR2. |
| **Boundary condition** | `src/Utils/Enum.cpp`, `src/Utils/Concept.cpp`, `src/Solver/BoundaryCondition.cpp`, `src/Mesh/Element.cpp`, `src/View/ViewSolver.cpp` | Add `BoundaryConditionImpl` and `BoundaryConditionDeviceImpl` plus dispatch switches; update `isWall` / topology / force integration when applicable. |
| **Physical / EOS / transport model** | `src/Utils/Enum.cpp`, `src/Solver/PhysicalModel.cpp` | Keep `#ifdef __SYCL_DEVICE_ONLY__` math branches; document new `PhysicalModelData` constants required by examples. |
| **Source term** | `src/Utils/Enum.cpp`, `src/Solver/SourceTerm.cpp`, `src/Utils/SystemControl.cpp`, `src/Solver/SpatialDiscrete.cpp` | Specialize `SourceTerm` and `SourceTermDevice`, add `System::setSourceTerm` overload, and wire into host/device volume kernels. |
| **Equation model** | `src/Utils/Enum.cpp`, `src/Utils/Concept.cpp`, `src/Solver/SimulationControl.cpp`, `src/Solver/VariableConvertor.cpp`, `src/Solver/ConvectiveFlux.cpp`, `src/Solver/ViscousFlux.cpp`, `src/Solver/BoundaryCondition.cpp`, `src/Solver/TimeIntegration.cpp`, `src/View/ViewSolver.cpp` | Add variable counts, `*Variable` bundle, concepts (`IsEuler`/`IsNS`/`IsCompressible`/`IsIncompressible`), state conversions, wave speeds, fluxes, BCs, and view variables. |
| **New file in `src/`** | New `src/<Layer>/<Name>.cpp` with include guards | Reconfigure CMake so `cmake/GlobFiles.cmake` regenerates `src/SubrosaDG.cpp`. |
