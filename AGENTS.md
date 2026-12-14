# AGENTS.md

Instructions for coding agents working on SubrosaDG.

## Project

SubrosaDG is a C++23 high-order discontinuous Galerkin (DG) CFD solver using a template-based architecture, Eigen, Gmsh, oneTBB (CPU), and SYCL (Intel, NVIDIA, and AMD devices).

## Repository map

- `ARCHITECTURE.md`: software architecture overview, compile-time wiring, host/device boundaries, and extension checklist.
- `src/Mesh/`: mesh reading, geometry, elements, basis functions, quadrature.
- `src/Solver/`: physical models, numerical fluxes, boundary conditions, spatial discretization, time integration.
- `src/Utils/`: shared types, concepts, constants, device matrices, system control.
- `src/View/`: raw binary output, ParaView output, runtime display.
- `examples/`: simulation cases; each `.cpp` builds an executable of the same base name.
- `cmake/`: build helpers, generated-source templates, vcpkg overlays.
- `docs/`, `utils/`, `develop/`, `libs/`: Doxygen/LaTeX notes, dev tools, experiments, bundled dependencies.
- `build/`: out-of-source build products (`build/bin/`, `build/out/`).
- `.agent/`: local artifacts from agent runs.

## Build environment

- Requires CMake >= 3.30, Ninja, and `VCPKG_ROOT`. Out-of-source presets in `CMakePresets.json` share `build/`.
- Linux uses Intel oneAPI `icpx` (`/opt/intel/oneapi/compiler/latest/bin/icpx`); IntelSYCL and oneTBB are required even for CPU builds. Run `source /opt/intel/oneapi/setvars.sh` in the same shell session before configuring, building, or running.
- GPU Release presets in `CMakePresets.json` support overriding the target GPU architecture at configure time via `-DSUBROSA_DG_SYCL_ARCH`, `-DSUBROSA_DG_CUDA_ARCH`, and `-DSUBROSA_DG_ROCM_ARCH`.
- Reuse the existing `build/` configuration when build type, compiler, backend, and targets already match; do not reconfigure per turn, delete `build/` routinely, or switch back to CPU after GPU validation.
- Read `develop/COLAB.md` first before running tasks on Google Colab.

## Validation and running examples

- Agents may configure, build, run one relevant example, and run targeted formatting/static analysis without asking. Follow the user's requested validation scope.
- There is no CTest suite. Validate solver changes with **one** representative example in Release (`Build examples in release` for CPU, or the matching Device/GPU Release preset). Avoid `all_examples` and stop once the selected case passes unless broader coverage is requested.
- Enable Agent mode before running (`SubrosaDG::System<SimulationControl> system{SubrosaDG::CommandLineEnum::Agent};` if no CLI flag exists). Pass an explicit iteration range to `setTimeIntegration` and a positive output interval or `-1` to `setViewConfig`, or Agent mode exits nonzero with a JSON config error.
- Route meshes and outputs to a dedicated run directory under `.agent/` (temporarily overriding hardcoded `build/out/<example_name>/` if needed). Restore temporary source edits after validation; do not rebuild solely to refresh the regular executable afterward, and note any temporary settings used by the validated binary.
- Use the read-only `system.setMesh(mesh_file_path)` overload (instead of passing `generateMesh`) whenever reusing an existing reference `.msh` so it is never overwritten in place.

```bash
source /opt/intel/oneapi/setvars.sh
# Only if no matching CPU Release config exists:
# cmake --preset "Build examples in release"
cmake --build build --target vortex_2d_ceuler --parallel
./build/bin/vortex_2d_ceuler
```

- For solver changes, check numerical behavior (residuals, conservation/analytical errors, lift/drag), not just build and exit status. Preserve numerical schemes, BC semantics, and precision unless changing them is intended; explain intentional numerical changes.
- When cross-commit numerical comparisons show unexpected differences, check that both runs used the same `.msh` (e.g., via `sha256sum`) and matching `examples/` parameters before investigating solver regressions.
- For performance comparisons, keep case, mesh, polynomial order, hardware, compiler config, and output settings consistent; separate init/warm-up from steady-state timing; recheck numerical results after arithmetic, precision, layout, or parallelism changes.
- Report what changed, the exact scope tested, and what remains unverified (with exact follow-up commands if the environment is unavailable). Never describe an unexecuted command as run.

## Code conventions

- Read `ARCHITECTURE.md` (for cross-module or extension work) and the relevant source and CMake files first; prefer current code over older notes and match surrounding style.
- Follow `.clang-format`, `.clang-tidy`, and `.editorconfig` (Google style, 2-space indent, 120 columns; `CamelCase` types/namespaces, `camelBack` functions, `lower_case` variables, trailing `_` members, `kCamelCase` constants).
- Many `src/` files use a `.cpp` extension but are included as headers with include guards; preserve this structure.
- Prefer explicit types over `auto`; use `auto` only when an explicit type cannot reasonably be written (e.g., lambdas).
- Reuse project scalar/index types and host/device abstractions; preserve matrix dimensions, storage order, and device-copyability.
- Avoid exceptions and repeated defensive checks in hot loops, flux evaluation, matrix ops, and device kernels. Validate inputs/config at setup or I/O boundaries and use compile-time constraints or debug assertions for internal invariants.
- Format only modified files—do not run the CMake `clang-format` target, which rewrites all files.
- Comment non-obvious numerical reasoning/invariants and update docs (including `ARCHITECTURE.md` when module boundaries, lifecycle flow, or extension points change) when behavior or public interfaces change.

## Generated files and change safety

- Store all agent artifacts (scripts, logs, meshes, outputs, profiles, figures) in separate directories under `.agent/`, keep them out of source changes, and preserve existing reference data.
- `src/SubrosaDG.cpp` (from `cmake/source/SubrosaDG.cpp.in` and `cmake/GlobFiles.cmake`), `build/include/Cmake.cpp` (from `cmake/source/Cmake.cpp.in`), and VS Code configs are CMake-generated; make persistent changes in their templates/collection logic and preserve user customizations.
- Do not modify bundled `libs/`, dependency versions, or vcpkg overlays unless required.
- Preserve unrelated local edits and avoid destructive Git commands unless explicitly requested.
