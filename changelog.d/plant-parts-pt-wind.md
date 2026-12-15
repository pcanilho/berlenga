### Added
- Mesh parts drawn under MultiMesh records (plant shoots) now move with wind and other vertex animation in the path tracer: each part record is captured as the raster draws it, and hits read the part's and its owner record's data (`ASSEMBLY_CUSTOM`).

### Fixed
- The path tracer's dynamic BLAS scheduler updates or holds a mesh and its parts together, so parts never lag the records they follow.
