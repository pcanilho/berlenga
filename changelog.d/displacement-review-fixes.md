### Fixed
- Tessellated displacement: diced copies of a large MultiMesh drew at other copies' places in raster (the GPU cull list was read by record), and ignored `DISPLACEMENT_SPACING`; both match path tracing now.
- Tessellated displacement: dice meshes are freed once nothing displaces in view, a second view in a frame no longer resizes the first one's, each path traced view keeps its own set of diced copies, and ground out of view no longer coarsens the ground in view.
- Path tracing: motion vectors come from the surface seen, not from what its first bounce hits.
- `TerrainMaterial3D`: grounds using a class map's surface slots (asphalt, paving, gravel, concrete) compile again, and their scans add to the relief.
- Tessellated displacement: a MultiMesh with instance bones or a baked animation is no longer diced (its records are bones, so copies were taken from the wrong ones).
