### Changed

- Path tracing persistent instances (`rendering/pathtracing/persistent_instances`): rested stand-ins and animated tet cage copies (`rendering/pathtracing/tet_cages`) now keep their slots too. A cage copy's level and off-view state are patched as it is queued each frame, so its rows are not rebuilt. Images are unchanged.
- `BERLENGA_PERSISTENT_VALIDATE=1` (development): every slot that would be kept is written again and compared with what it held. Each difference is printed as an `RT_PERSISTENT_MISMATCH` line.
- The Precheck's TLAS fill budget is lowered to match (`tools/tlas_cpu_budget.json`).
- Path tracing: a captured merged MultiMesh now rebakes with one buffer copy from its capture instead of a compute dispatch with its own descriptor set. `BERLENGA_TLAS_CPU_STATS` adds an `RT_TLAS_MERGE` line (merged BLAS calls, rebakes, dispatches and copies, and their cost).
- Path tracing persistent instances: merged and captured MultiMeshes keep their slots too. Their merged BLAS is still baked every frame, and the slot's entry is patched when it changes. Images are unchanged.

### Fixed

- Path tracing persistent instances: tet-caged copies vanished after the first frame in scenes where no other MultiMesh copies were expanded.
- Path tracing persistent instances: a MultiMesh whose rested surface was still waiting for its tet cage could keep a slot that went on tracing the plain mesh after the cage landed.
