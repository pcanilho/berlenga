### Added
- PhysX, Blast and Flow in Android x86_64 (emulator) and iOS simulator templates.
- `physics/physx_3d/water/caustics_map_size` (2048, 512 on phones): the size of the water's caustics map.
- Self-checking phone scenes: `docs/bench/phone_physics`, `phone_cloth`, `phone_fluid`, `phone_water`, `phone_lens`, `phone_physx`.

### Changed
- `PhysXCloth3D` solves on worker threads when on the CPU, and skips its collision queries when nothing is near. The motion is the same; several cloths cost about half.

### Fixed
- `PhysXParticleFluid3D` set to the PBD solver stayed inert without CUDA; it now runs on the MPM solver.
- Garments, strand hair and fluids say what the GPU lacks instead of failing in the driver; screen-space fluid falls back to an isosurface.
- A project whose physics engine isn't in the build says so instead of silently using the default one.
