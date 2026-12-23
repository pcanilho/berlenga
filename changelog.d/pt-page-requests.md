### Changed

- Path tracing now tells the terrain's virtual texture which pages the camera sees, as raster does, so the page cache holds the ground in view instead of filling by distance (`rendering/terrain/virtual_texture/feedback`, on).
