### Changed

- Path tracing persistent instances (`rendering/pathtracing/persistent_instances`): rested stand-ins and animated tet cage copies (`rendering/pathtracing/tet_cages`) now keep their slots too. A cage copy's level and off-view state are patched as it is queued each frame, so its rows are not rebuilt. Images are unchanged.
- `BERLENGA_PERSISTENT_VALIDATE=1` (development): every slot that would be kept is written again and compared with what it held. Each difference is printed as an `RT_PERSISTENT_MISMATCH` line.
- The Precheck's TLAS fill budget is lowered to match (`tools/tlas_cpu_budget.json`).
