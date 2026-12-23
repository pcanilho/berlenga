### Fixed
- Path tracing: switching distance fog or volumetric fog off no longer draws the view raster until the pipeline without fog is built; the one with fog stands in and draws no fog (#733).
