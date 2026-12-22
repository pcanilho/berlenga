### Added
- PhysXWaterSurface3D: the plunging lips can be shaped on the GPU from one small record per crest ring (`physics/physx_3d/water/breakers_gpu`, off until measured; `breakers_gpu_samples` sets the curl's sample count). Both lip settings apply on the next frame.
- GPU lips options, off until judged: `breakers_gpu_root` sets each lip's root on the surface as drawn this frame; `breakers_gpu_splash` adds the splash-up the landed jet throws ahead of it. `breakers_crest_spacing` sets the distance between the lips' cross-sections.
- Water bench: `--ab` also flips project settings in one launch and reports physics and lip time.
