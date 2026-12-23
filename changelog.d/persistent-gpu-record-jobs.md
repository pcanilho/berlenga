### Changed

- Path tracing persistent instances (`rendering/pathtracing/persistent_instances`): a MultiMesh whose copies the GPU record pass writes (`rendering/pathtracing/gpu_tlas_records`) now keeps its slot, its record jobs and its geometry rows across frames, instead of being gathered, expanded and uploaded again every frame. Images are unchanged.
- `BERLENGA_TLAS_CPU_STATS` adds an `RT_TLAS_MM_REFUSE` line: why each listed MultiMesh didn't keep a slot.
- The Precheck's grass launch gates the per-frame TLAS fill work (`tools/tlas_cpu_gate.py`, budget in `tools/tlas_cpu_budget.json`). It fails when steady-state rows rebuilt, instances written or MultiMeshes not kept per frame grow.

### Fixed

- Path tracing recorded hit groups (`rendering/pathtracing/precompile/recorded_hit_groups`): the records file now carries the engine build, so another build's material code in a shared shader cache is no longer compiled at start-up (it failed on every pipeline variant and stalled frames). A recorded hit group that fails to compile is dropped, and a failed hit group is always reported as a warning.
