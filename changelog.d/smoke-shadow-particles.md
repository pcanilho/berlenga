### Fixed
- Smoke shadows from GPUParticles3D fall under the smoke: particles in world coordinates (the default) had the emitter's position added twice (#601).
- One Layer smoke shadows no longer break into speckles on surfaces level with the smoke; it now keeps the smoke's front depth (a Beer shadow map) (#601).
