### Added
- Path tracing and raster: surfaces whose shader writes `DISPLACEMENT` are diced finely every frame (`rendering/pathtracing/tessellated_displacement`), with a rate controller that holds the dice rate while the needed triangles stay within the budget band.
