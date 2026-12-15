### Added
- Streamed geometry draws in the raster from its resident pages: a GPU cut per camera and shadow view, drawn by the mesh shading path, asking for the pages it misses (`rendering/streaming/raster_pages`, off until a 4090 A/B). Cached page files of compressed meshes rebuild once.
