### Fixed
- The first `PhysXFlow3D` in a scene no longer holds frames while its compute pipelines are made: worker threads make them, and loading screens wait for them. `PhysXFlow3D.prepare_pipelines()` makes them ahead (#1319)
- Loading screens also wait for the simulation shaders of `GPUParticles3D` (#1319)
