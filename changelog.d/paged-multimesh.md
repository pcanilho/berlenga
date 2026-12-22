### Added
- Geometry streaming: MultiMesh copies draw from their geometry pages too (Forward+ mesh shading with `rendering/streaming/raster_pages`): each view's page traversal walks the copies the MultiMesh cull keeps, each copy only as far down the hierarchy as its distance allows, so plant fields of foliage meshes draw streamed, border-dilated leaves.
