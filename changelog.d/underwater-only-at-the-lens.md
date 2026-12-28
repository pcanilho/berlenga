### Fixed

- `PhysXWaterSurface3D`: the underwater view's full-screen fog and underside are drawn only with the camera in the water or about half a meter over it, no longer up to 4 m above any water. They also made every water pixel of the frame shade twice.
- Forward+: a screen-reading material with `depth_test_disabled` (the underwater fog, a full-screen overlay) no longer takes part in the two-layer refraction, which shaded it an extra time.

### Added

- `BERLENGA_PEEL_REUSE_STATS=N` prints, every N frames, the surfaces that refract the scene and how many of their pixels are shaded once.
