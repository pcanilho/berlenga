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

RTX 4090, a night street with a train at 1281x721, trace in ms:

| | One dispatch | One dispatch a bounce |
| --- | --- | --- |
| As it was | 30.6 | 17.8 |
| Grid without its random ray | 11.2 | |
| No grid | 7.8 | 8.2 |

So the grid took 22.9 of 30.6 ms, 19.4 of it the random ray, and 9.6 when it ran in a dispatch whose threads were still
in order. Without the grid, one dispatch a bounce gains nothing here. The 4090 time with this change is still to come.

## What others do

- Unreal Engine 5.6-5.7 MegaLights samples and traces its translucency volume and volumetric fog in passes of their
  own, with one shared volume for both. PlayStation 5 at 1080p, 1 sample: about 1.4 ms for the volumes' sampling, rays,
  shading, light list and denoising (SIGGRAPH 2025, Advances: *MegaLights: Stochastic Direct Lighting*). The cell size
  is `r.MegaLights.Volume.GridPixelSize` by `GridSizeZ`.
- RTX Remix fills a froxel grid of 1/16 of the render size by 48 slices with 8 light candidates a cell, and accumulates
  up to 254 frames (its lighting settings page). At 1280x720 that is 173,000 cells.
- This grid: 1/8 by 64 slices, 921,600 cells at 1280x720, one ray set each, 10 frames' memory.
- Unreal's Lumen, for the indirect light alone: cells of 32 pixels (64 at the lower setting), 3x3 directions a cell,
  through a world-space radiance cache with a budget of probes a frame (`r.Lumen.TranslucencyVolume.*`).
- idTech 8 (DOOM: The Dark Ages) lights particles and glass from one froxel irradiance volume, written with the fog's
  scattering (Sousa, SIGGRAPH 2025, Advances). Assassin's Creed Shadows relights 1024 probes a frame (same course).

Lumen and Assassin's Creed Shadows take this light at far fewer points than this grid did. None of the sources read says
whether cells behind the depth buffer are skipped.

## What it does now

After the trace, three launches of a raygen variant of their own (`RT_LIGHT_GRID_VARIANT`: the path core's flag bit with
sample mode 3, so no new flag bit), timed as `PT Light Grid Reach`, `Bounce` and `Cells`:

1. `RT_PASS_GRID_REACH`: each tile finds the farthest surface in its pixels from the depth the trace wrote. The sky
   counts as every slice.
2. `RT_PASS_GRID_BOUNCE`: each block of cells takes one ray for the sky and the light bounced off the scene, from a
   random point in the block in a random direction, its hit reordered before it is shaded.
   `transparent_lighting/bounce_block` sets the block: 1 (default), 2 or 4 cells a side, so 2 is an eighth of the rays. Above 1
   the light can cross a thin wall by up to a block and blurs next to glowing surfaces, so it is off.
3. `RT_PASS_GRID_CELLS`: each cell takes its sun and lamp rays as before, and the indirect light from the 8 blocks around
   it, weighted by distance. That average also carries less noise than the cell's own ray did.

Blocks and cells deeper than the tile and the 8 around it can read are written as empty without a ray: nothing drawn there
passes the depth test. The filter between slices and tiles is covered by one slice and one tile, and one more slice is
margin.

A frame with a transparent material that has the depth test off or inverted refreshes every cell, since such a material
shows through walls. The passes stop 30 frames after the last transparent was drawn, so a puff of smoke comes back to
settled cells. Until the variant is compiled, transparents take the raster lights.

A cell that comes back into view starts from its first sample. Its mean is over the updates it has had, up to 10, and
then the moving average it always was. So an uncovered cell is noisier for its first frames than before, when it was kept
up to date behind the wall.

## Checked

Software Vulkan (lavapipe, no reordering), a room with two lamps, the sun, a sky and five glass panes, some behind walls:

- With a ray a cell, the old and the new build, 150 settled frames: 99.9999% of the pixel values identical, largest
  difference 1.5e-5. The same panes without the depth test, seen through the walls: 59 of 59 frames identical.
- Skipped cells filled with a value of 10,000 instead of 0: 60 of 60 frames identical, so nothing reads them. With the
  limit drawn 6 slices too near, the same fill shows at once, so the test would have caught it.
- Blocks of 2 against a ray a cell, ten opaque panes at 480x270, the mean of 250 frames: the median pixel differs by 3.5%
  and three in four by under 7.0%, the same as two halves of one run differ (3.5% and 6.9%). The worst 1% differ by 41%
  against 22%: a pane 0.3 m from a glowing strip, whose light changes within a block. The mean is 2.0% lower, the noise
  from frame to frame 12.7% against 14.7%. A block spans 16 pixels here too, so at the game's sizes it covers a smaller
  part of the view than in this test.
- The panes hidden for 10 frames: the first frame back is 17% off the settled light, as any settled frame is, and was 39%
  off when the grid stopped at once.

## Next, if it still costs much

- Shade the random ray as a bounce (the bounce hit group and the radiance cache) and not as a camera hit. This changes
  the light slightly, since the cache carries further bounces.
- The sun and lamp rays: 3.4 ms of the measured frame. Sampling them for the fog's volume and this grid at once, as
  MegaLights does, or fewer cells.
