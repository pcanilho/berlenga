### Changed
- Compute shaders of liquids, sand, strand hair and skinned cloth compile on worker threads while their scene loads, are cached on disk and baked into exports; a scene with them wakes without a freeze (#1008)
- Flow keeps its pipelines after the last fire or smoke node is freed, so a scene that comes back does not build them again (#1008)
- Hair cards are baked on a worker thread and kept for a groom that is loaded again (#1008)
- `SoftBody3D` on the processor solves on worker threads during the rigid step and looks up nearby shapes once per body (#1008)

### Added
- `PhysX.get_compute_kit_counts()`, `PhysX.get_hair_card_counts()` and `PhysX.get_soft_body_counts()` (#1008)

### Fixed
- Buoyancy, water pushers and debris flows no longer read a collision shape's debug mesh back from the graphics card to get its size (#1008)
- A soft body point touching two shapes is pushed out of the one it is deepest in (#1008)
- Freeing a material or shader no longer compiles its queued pipelines first (#1008)
- A mesh read in the frames after it was made no longer waits for the graphics card (#1008)
- Water writes its remembered shader features on a worker thread (#1008)
