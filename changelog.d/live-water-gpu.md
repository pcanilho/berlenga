### Added
- PhysXLiveWater3D can solve its virtual pipes on the GPU (project setting `physics/physx_3d/water/live_water_gpu`, off until timed on a GPU): the water stays on the GPU and the surface, queries and wetness read a copy brought back a few ticks behind. Stepped in lockstep it gives the same depths as the CPU solver. Streaming areas stay on the CPU.
