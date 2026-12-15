<div align="center">

<img src="docs/assets/subrosadg-logo.png" alt="SubrosaDG Logo" width="260" />

# SubrosaDG

**A Header-Only C++23 High-Order Discontinuous Galerkin CFD Solver for CPUs and Multi-Vendor GPUs**

[![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)](CMakeLists.txt)
[![Backends](https://img.shields.io/badge/Backends-oneTBB%20%7C%20SYCL%20%7C%20CUDA%20%7C%20ROCm-76B900)](CMakePresets.json)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

[Showcase](#showcase) · [Highlights](#highlights) · [Capabilities](#capabilities) · [Performance](#gpu-performance) · [Quick Start](#quick-start) · [Documentation](#documentation) · [Roadmap](#roadmap)

</div>

---

SubrosaDG is an open-source computational fluid dynamics (CFD) solver built on the **high-order discontinuous Galerkin (DG)** method. Written as a pure compile-time C++23 template library, it eliminates virtual dispatch on the hot path and pairs **Eigen + oneTBB** on CPUs with a portable **SYCL 2020** backend targeting **Intel, NVIDIA, and AMD GPUs**.

## Showcase

<table>
  <tr>
    <td align="center" width="50%">
      <!-- Replace with MP4/GIF/PNG for examples/pbt_3d_incns.cpp -->
      <br />
      <em>[ Animation / Image Placeholder: 3D Pitched-Blade Turbine Mixer ]</em>
      <br /><br />
      <strong>3D Pitched-Blade Turbine Mixer</strong> (<a href="examples/pbt_3d_incns.cpp"><code>pbt_3d_incns.cpp</code></a>)<br />
      <sub>Hybrid Tet/Pyr/Hex · ALE Sliding Interface · Weakly Compressible NS (BR2 + SSPRK3)</sub>
    </td>
    <td align="center" width="50%">
      <!-- Replace with MP4/GIF/PNG for examples/vawt_2d_incns.cpp -->
      <br />
      <em>[ Animation / Image Placeholder: 2D Vertical-Axis Wind Turbine ]</em>
      <br /><br />
      <strong>2D Vertical-Axis Wind Turbine</strong> (<a href="examples/vawt_2d_incns.cpp"><code>vawt_2d_incns.cpp</code></a>)<br />
      <sub>Hybrid Tri/Quad Boundary Layer · 3-Bladed NACA 0018 · ALE Sliding Interface</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <!-- Replace with MP4/GIF/PNG for examples/delta_3d_cns.cpp -->
      <br />
      <em>[ Animation / Image Placeholder: 3D Slender Delta Wing ]</em>
      <br /><br />
      <strong>3D Slender Delta Wing</strong> (<a href="examples/delta_3d_cns.cpp"><code>delta_3d_cns.cpp</code></a>)<br />
      <sub>3D Compressible NS · Ma = 0.3, AoA = 12.5°, Re = 4000 · HLLC + BR2</sub>
    </td>
    <td align="center" width="50%">
      <img src="https://github.com/user-attachments/assets/9c9888e2-6efb-4892-884e-c11a366951b8" alt="Interactive Braille TUI Residual Monitor on RTX 4090" width="100%" /><br />
      <strong>Interactive Terminal UI</strong> (<a href="src/View/CommandLine.cpp"><code>CommandLine.cpp</code></a>)<br />
      <sub>Real-Time ANSI/Braille Residual Curves · Structured Agent JSONL Mode</sub>
    </td>
  </tr>
</table>

## Highlights

- **Zero-Overhead Compile-Time C++23 Architecture** — Header-only CMake `INTERFACE` library parameterized by `SimulationControl` policies (`SolveControl`, `NumericalControl`, and equation bundles) with compile-time element dispatch and zero virtual calls in solver loops.
- **High-Order Hybrid & Rotating Meshes** — Arbitrary-order `P1`–`P5` isoparametric curved elements (including Bergot pyramids) with ALE rigid-body rotation and cached non-conforming sliding interfaces.
- **Portable CPU & Multi-Vendor GPU Execution** — Column-major Eigen AoS + oneTBB on CPUs; SYCL 2020 SoA kernels (`UsmBuffer`, `ArrayView`, `ElementWorkGroup`, bank-conflict-free `SharedMatrix` within a portable 32 KiB budget) targeting Intel, NVIDIA, and AMD GPUs.
- **End-to-End High-Order Workflow** — Native arbitrary-order VTK Lagrange `.vtu` export (parallel LZ4 compression, integrated wall `Force`), asynchronous Zstandard `.zst` checkpoints (`LastStep` / `LowOrder`), full-screen Braille TUI, and structured Agent JSONL output.

## Capabilities

| Category | Supported Features |
|---|---|
| **Dimensions & Elements** | 1D (`Line`), 2D (`Triangle`, `Quadrangle`, hybrid), 3D (`Tetrahedron`, `Pyramid`, `Hexahedron`, hybrid); isoparametric curvilinear `P1`–`P5` nodal Lagrange basis via Gmsh |
| **Governing Equations** | Compressible Euler & Navier–Stokes (`IdealGas`, `Constant` / `Sutherland` transport); Weakly Compressible Euler & Navier–Stokes (optional `Boussinesq` buoyancy source term) |
| **Numerical Fluxes** | Convective: `Central`, `LaxFriedrichs`, `Roe`, `HLLC`, `TRRS` · Viscous: `BR1`, `BR2` |
| **Time Integration & ALE** | `ForwardEuler`, `HeunRK2`, `SSPRK3` · ALE rigid-body rotation and non-conforming sliding interfaces with angular-envelope candidate caching |
| **Boundary Conditions** | `RiemannFarfield`, `VelocityInflow`, `PressureOutflow`, `AdiabaticSlipWall`, `AdiabaticNonSlipWall`, `IsoThermalNonSlipWall` (`Steady` / `TimeVarying`), `Periodic` |
| **Compute & I/O** | CPU (`Eigen` + `oneTBB`), GPU (`SYCL` / `CUDA` / `ROCm`) · Async `.zst` checkpoints, arbitrary-order `.vtu` (LZ4, `Vorticity`, `QCriterion`, `Lambda2`, wall `Force`), `Tui` & `Agent` CLI |

Browse [`examples/`](examples/) for 34 ready-to-run cases spanning 1D–3D Euler/NS, curved airfoils, buoyancy cavities, and rotating turbomachinery.

## GPU Performance

SubrosaDG's SYCL backend is co-designed around DG operator arithmetic intensity and per-SM L2/shared-memory budgets. On the 3D rotating-sphere FP64 benchmark (`rotatingsphere_3d_incns`, 29,524 hexahedra, p = 3, BR2 + SSPRK3) measured on an **NVIDIA GeForce RTX 4090** (`sm_89`), both volume kernels saturate the hardware FP64 pipeline (`VolFlux` at 1.29 TFLOP/s, `VolGrad` at 1.25 TFLOP/s) with only 0.044 ms/step host dispatch overhead via a single in-order SYCL queue.

<div align="center">
  <img src="docs/assets/sycl-roofline-4090.png" alt="SYCL 2020 Mapping and RTX 4090 vs. A100 FP64 Roofline" width="100%" />
</div>

See the *SYCL GPU Execution Architecture and Algorithm-Driven Optimization* section in [`docs/develop-note/develop-note.tex`](docs/develop-note/develop-note.tex) for the full Nsight Compute Roofline analysis and A100 projection.

## Quick Start

### Prerequisites

- **Linux (Ubuntu / Fedora)** with Intel oneAPI DPC++/C++ Compiler (`icpx`), IntelSYCL, and oneTBB (required for both CPU and GPU builds)
- **CMake** >= 3.30, **Ninja**, and **vcpkg** (`VCPKG_ROOT` set; dependencies in [`vcpkg.json`](vcpkg.json) are resolved automatically)
- **Containerized setup**: a ready-to-use environment is provided under [`.devcontainer/`](.devcontainer/)

### Build and Run an Example

```bash
# Initialize the Intel oneAPI environment
source /opt/intel/oneapi/setvars.sh

# Configure Release build (see CMakePresets.json for CPU and GPU presets)
cmake --preset "Build examples in release"

# Build and run a single case (34 cases available under examples/)
cmake --build build --target vortex_2d_ceuler --parallel
./build/bin/vortex_2d_ceuler
```

## Documentation

| Document | Scope |
|---|---|
| [`ARCHITECTURE.md`](ARCHITECTURE.md) | Layered module map, compile-time wiring, simulation lifecycle, Host/Device boundary, and solver extension checklist |
| [`docs/develop-note/develop-note.tex`](docs/develop-note/develop-note.tex) | Mathematical formulations, DG discretization, matrix layouts, and SYCL GPU Roofline optimization (XeLaTeX source) |
| [`AGENTS.md`](AGENTS.md) | Build environment rules, Agent-mode validation workflow, code conventions, and change safety guidelines |

## Roadmap

Upcoming engineering and numerical milestones:

- [ ] Direct-DG (DDG) viscous discretization
- [ ] Tensor-product GLL quadrature for quadrangles and Duffy GLL/GRL quadrature for triangles
- [ ] Local Time Stepping (LTS) with time Gaussian integration
- [ ] Inviscid & viscous Magnetohydrodynamics (Ideal MHD / HLLD) and local divergence-free projector
- [ ] MPI + oneTBB hybrid multi-node CPU parallelization
- [ ] MPI + SYCL hybrid multi-GPU parallelization

<details>
<summary><strong>Completed Milestones</strong></summary>

- [x] Gmsh mesh reader (reconstruct adjacency information)
- [x] 1D / 2D / 3D Euler & Navier–Stokes equations (compressible & weakly compressible EOS)
- [x] Curvilinear isoparametric meshes & 2D/3D hybrid meshes (triangle/quadrangle, tetrahedron/pyramid/hexahedron with Bergot pyramid basis)
- [x] Nodal Lagrange basis functions & face-trace restriction optimization
- [x] GEMM-form operators (Eigen AoS on CPU, SYCL SoA on GPU)
- [x] Convective fluxes: Central, Lax–Friedrichs, Roe, HLLC, and weakly compressible TRRS
- [x] Viscous fluxes: BR1 and BR2 schemes
- [x] Source terms (Boussinesq approximation)
- [x] Boundary conditions: Riemann farfield, velocity inflow / pressure outflow, adiabatic & isothermal walls, time-varying BCs, periodic topology
- [x] Arbitrary Lagrangian–Eulerian (ALE) rotating meshes with cached non-conforming sliding interfaces
- [x] Parallel CPU execution (oneTBB) and portable GPU acceleration (SYCL 2020 with `UsmBuffer`, `ArrayView`, `ElementWorkGroup`, `SharedMatrix`)
- [x] Asynchronous Zstandard (`.zst`) binary checkpoints and auto-initialization (`LastStep` / `LowOrder`)
- [x] Native arbitrary-order VTU visualization (VTK Lagrange cells, parallel LZ4 compression, integrated wall `Force`)
- [x] Terminal UI residual visualization (ANSI/Braille full-screen plot) and Agent JSON Lines CLI mode
- [x] DG discretization, variable storage, and SYCL GPU Roofline documentation (`docs/develop-note/develop-note.tex`)
- [x] Dockerfile and `devcontainer.json`

</details>

## License

SubrosaDG is released under the [MIT License](LICENSE).
