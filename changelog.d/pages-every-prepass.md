### Fixed
- Surfaces drawn from streamed geometry pages (`rendering/streaming/raster_pages`) no longer turn black or into holes in raster when the depth pass also writes triangle IDs or motion vectors: it now draws the same pages as the colour pass.
