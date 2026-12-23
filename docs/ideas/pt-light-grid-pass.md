# The transparents' light grid in its own pass

`rendering/pathtracing/transparent_lighting` lights rain, splashes, smoke and glass from a camera-aligned grid of cells
that the path tracer refreshes every frame (`plight_update()` in `scene_raytracing_raygen.glsl`). It runs only when
`rendering/pathtracing/max_transparency_layers` is 0: with traced transparency nothing reads it.

## Why it moved

The refresh was the last call of the main trace's raygen. Each pixel's thread refreshed one cell at the end of its path:
a shadow ray to the sun, one to a lamp, and one ray in a random direction, shaded as a camera hit is. Three things made
that a poor place for it:

- By then shader execution reordering has scattered the threads, so neighbours in a subgroup work on unrelated cells.
- The random ray was traced and shaded without a reorder, so every subgroup ran many materials' hit shaders in turn.
- All of its code was compiled into the main raygen.

On an RTX 4090 a night city interior at 1281x721 spent 9.9 ms in the pass that finishes the paths, where the grid ran
when the path core splits the trace, against 1.0 ms in a meadow whose settings leave the grid off. That difference is
not all the grid's. The measurement that separates it, and the time with this change, are still to come.

## What others do

- Unreal Engine 5.6-5.7 MegaLights samples and traces its translucency volume and volumetric fog in passes of their
  own, with one shared volume for both. PlayStation 5 at 1080p, 1 sample: about 1.4 ms for the volumes' sampling, rays,
  shading, light list and denoising (SIGGRAPH 2025, Advances: *MegaLights: Stochastic Direct Lighting*). The cell size
  is `r.MegaLights.Volume.GridPixelSize` by `GridSizeZ`.
- RTX Remix fills a froxel grid of 1/16 of the render size by 48 slices with 8 light candidates a cell, and accumulates
  up to 254 frames (its lighting settings page). At 1280x720 that is 173,000 cells.
- This grid: 1/8 by 64 slices, 921,600 cells at 1280x720, one ray set each, 10 frames' memory.

Neither source says that it skips cells behind the depth buffer.

## What it does now

After the trace, two launches of a raygen variant of their own (`RT_LIGHT_GRID_VARIANT`: the path core's flag bit with
sample mode 3, so no new flag bit), timed as `PT Light Grid`:

1. `RT_PASS_GRID_REACH`: each tile finds the farthest surface in its pixels from the depth the trace wrote. The sky
   counts as every slice.
2. `RT_PASS_GRID_CELLS`: each cell up to the deepest reach of its tile and the 8 around it takes its rays as before, with
   the random ray's hit reordered before it is shaded. Cells beyond that are written as empty without a ray: nothing
   drawn there passes the depth test. The filter between slices and tiles is covered by one slice and one tile, and
   one more slice is margin.

A frame with a transparent material that has the depth test off or inverted refreshes every cell, since such a material
shows through walls. A frame that draws no transparents skips the pass; until the variant is compiled, transparents take
the raster lights.

A cell that comes back into view starts from its first sample. Its mean is over the updates it has had, up to 10, and
then the moving average it always was. So an uncovered cell is noisier for its first frames than before, when it was kept
up to date behind the wall.

## Checked

Software Vulkan (lavapipe, no reordering), a room with two lamps, the sun, a sky and five glass panes, some behind walls:

- The old and the new build, 150 settled frames: 99.9999% of the pixel values identical, largest difference 1.5e-5.
- Skipped cells filled with a value of 10,000 instead of 0: 60 of 60 frames identical, so nothing reads them. With the
  limit drawn 6 slices too near, the same fill shows at once, so the test would have caught it.
- The same panes without the depth test, seen through the walls: 59 of 59 frames identical to the old build.

## Next, if it still costs much

- Shade the random ray as a bounce (the bounce hit group and the radiance cache) and not as a camera hit. This changes
  the light slightly, since the cache carries further bounces.
- Fewer cells, as the two engines above.
