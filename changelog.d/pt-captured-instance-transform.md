### Fixed
- Path tracing: captured MultiMesh copies (grass) run their shader with their own instance transform, as raster does. Every blade of a tile had read the tile's origin as its base and its height off the node, so captured grass shaded a tile at a time and too light.
