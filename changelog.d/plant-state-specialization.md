### Changed

- The plant vertex shaders leave out their per-vertex wind code when the wind was already worked out per plant, on by default (`rendering/gpu_driven/instance_state_specialization`).

### Fixed

- Trees with instanced leaf shoots work out their wind once per tree in raster, not for every leaf vertex of every pass.
