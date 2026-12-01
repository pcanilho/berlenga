### Fixed

- PhysXWaterSurface3D: before its first height field (or headless) a body answers the water contract at its rest level instead of NaN, so its depth, flow and load are no longer read as no water.
