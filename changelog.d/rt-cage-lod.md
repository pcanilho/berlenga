### Added
- Path tracing: plants traced through tetrahedral cages use the coarsest cage level whose sway stays within a pixel of the finest one, down to one rigid instance, so far copies put far fewer instances in the TLAS (rendering/pathtracing/tet_cage_lod, tet_cage_lod_pixel_error).
