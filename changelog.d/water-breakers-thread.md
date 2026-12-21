### Changed
- PhysXWaterSurface3D: the plunging lips are built and packed for the renderer on the surface's own thread and handed over later in the same frame, so the tick no longer waits for them; the same lips (`physics/physx_3d/water/breakers_thread`, on).
