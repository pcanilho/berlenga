### Fixed
- Path tracing: hollow ground and other hollow meshes no longer show whole black triangles where the light grazes them.
- `Landscape3D`: a crater's lip shades as a rounded crest instead of a zigzag along the grid.
- `TerrainMaterial3D`: soil turned by a height edit covers the crater's bowl and walls (no grass patches left on them), and its scorch is soot without a wood fire's white ash. Grazing terracettes, rain gullies, slumps and rock ledges stay off it.
- `TerrainMaterial3D`: grazing terracettes are drawn where collision and grass have them. Away from the landscape's first chunk they were laid out from a position offset twice, so they missed the soil depth and the turned soil under them.
