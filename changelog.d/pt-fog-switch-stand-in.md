### Fixed
- Path tracing: switching distance fog or volumetric fog off no longer draws the view raster until the pipeline without fog is built, also when a material brings in a new feature in the same frame; a pipeline with fog stands in and draws no fog (#733).
