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
2. `RT_PASS_GRID_BOUNCE`: each cell takes one ray for the sky and the light bounced off the scene, from a random point in
   it in a random direction, its hit reordered before it is shaded. The ray is a bounce ray: where the radiance cache
   knows the surface it meets, it reads the light there and the material never runs, as the paths' own bounces do and as
   Lumen's translucency volume reads its world-space cache. A camera ray's hit, as before, ran the whole material and
   its light samples, and left out light that had bounced more than once. Glowing surfaces that are light sources are
   still shaded: their cells hold an emission weighted for paths that also sampled it, and this ray does not.
   `transparent_lighting/bounce_block` lets a block of 2 or 4 cells a side share a ray. It is 1, since blocks showed: see
   below.
3. `RT_PASS_GRID_CELLS`: each cell takes its sun and lamp rays as before, and the indirect light from its own ray, or
   with blocks from the 8 around it, weighted by distance.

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
- Against a reference that follows each cell's ray for up to 8 more bounces without the cache, ten opaque panes, the mean
  of 500 frames whose grid averages 200 updates:

  | | Mean light | RMS difference |
  | --- | --- | --- |
  | A camera ray's hit a cell (before) | -7.8% | 9.5% |
  | The same, shared by blocks of 2 | -9.9% | 16.2% |
  | A bounce ray a cell, with the cache | -1.4% | 2.3% |

- Blocks of 2 lose light next to walls and floors (up to 7.7% on a pane near the floor), since they blend in rays that
  start inside them, let it cross a wall, and smear the pool of light under a glowing strip.
- The panes hidden for 10 frames: the first frame back is 17% off the settled light, as any settled frame is, and was 39%
  off when the grid stopped at once.

## Old light: the cells age

A cell of the radiance cache kept its mean of 64 samples however long ago they came, so after a lamp went out its light
stayed, on glass and also in the path tracer's own bounces, which read the same cells. The cache's resolve now ages every
cell (raytracing_radiance_cache_inc.glsl): the sample count decays by 1/64 a frame, a cell unwritten for 32 frames is no
longer read (both as SHaRC 1.8's frame limits), and a short mean beside the long one tells when the light changed (the
multiscale mean estimator of surfel GI, Halen et al. 2021), which makes the long mean forget.

- Cells at a 1280x720 trace's sample rate, light left 28 and 44 frames after the lamps go off: 55% and 42% before, 31% and
  20% now. Nothing moving: the same mean, frame to frame noise of a cell 2.9% (2.4% before), 0.5% of cells unread, as
  before.
- A door shut on a room lit through it, light left after 12, 20 and 30 frames. Panes: 25%, 12%, 4.5% with the grid
  shading its own hits (before the cache), 30%, 15%, 5.5% now. Opaque surfaces: 16%, 10%, 7% before, 9%, 4%, 2% now.
- A dark tunnel sliding over the room at 15 m/s: the panes fade alike with the cache off, with the old rule and with this.
- The grid's rays no longer count as training rays (they record nothing), and are diffuse bounces, so a hit they shade
  takes `light_indirect_energy`. Bias against the 8 bounce reference +0.35% before, -0.37% after, both inside the 4% that
  means of 200 updates wander.

- A cell needs about one sample every 7 frames to stay readable. A gorge 2 km long traced at 1920x1080, first bounces after
  30 frames: 5.7% shade their hit against 4.6% with the old rule, 49% end in the cache, 45% leave to the sky. The ray
  traced GI tier trains with about an eighth of the samples, so its cells live 8 times longer.

Not measured: the 4090's cost, and the ray traced GI tier's share of unread cells.

## Glass showed the grid (23 Dec 2026)

RTX 4090 stills: the windows of a lit carriage at night, seen from inside, had soft blotches a cell or more wide. In a small
lit room with a blended pane against the dark (lavapipe, 480x270, cells 8 pixels wide), three causes:

1. A cell the pane cuts through holds a mix of the light on both sides, another mix in each cell. The pattern stood
   still and the pane was 28% too dark. A surface now reads the grid off itself, on the viewer's side, as far as the cells the
   filter reads reach along its normal. It is the surface bias of probe volumes (Majercik et al., *Dynamic Diffuse Global
   Illumination with Ray-Traced Irradiance Fields*, JCGT 2019). Particles have no sides and read where they are.
2. Ten updates' mean of one random ray flickers. A cell now averages up to 64, and goes back to 10 once a short mean of 8
   has left the long one by a quarter to a half (the two means of Barre-Brisebois et al. 2019 and Halen et al. 2021). RTX
   Remix averages up to 254. The short mean uses the direction image's free channel.
3. The cell's mean direction was lit as a point light, so smooth glass got a spark in one cell and none in the next.
   The highlight now is as wide as the light: a von Mises-Fisher lobe with the mean direction's length (Banerjee et al.
   2005) adds 1 / (2 kappa) to the GGX lobe's squared width (Wang et al. 2009). Frostbite widens its lightmaps'
   highlight by the same length (O'Donnell, GDC 2018), by a fit.

| The pane | Before | Now | Fully traced (4 layers) |
| --- | --- | --- | --- |
| Mean light | 0.044 | 0.065 | 0.062 |
| Blotches: spread of 4-pixel blocks round a smooth fit, mean of 24 frames (60 traced) | 12.1% | 6.1% | 3.9% |
| Frame-to-frame noise of 8-pixel blocks | 8.8% | 2.1% | 14.5% (undenoised) |

A lamp switched off, light left on glass after 8 / 12 / 20 / 30 frames: 44 / 34 / 23 / 20% before, 63 / 47 / 29 / 21%
now. The bias reads past thin things right in front of a pane, closer than a cell.

A pane whose material has a bright albedo still scatters light like paint, traced or not: clear glass wants a black one, or
Transmission.

## Spots from small bright lamps (24 Dec 2026)

A fence lit from the grid showed bright spots a cell wide. The grid found emissive surfaces only with its blocks' rays, one
uniform ray each, so a small bright one was hit now and then, and each hit lit one block for as long as its mean lasts.

The cells now sample emissive surfaces as they do lamps: four points of the emissive pool (emissive_pool.glsl), evenly spaced
through it, go into the lamps' reservoir (resampled importance sampling, Talbot et al. 2005; RTXDI's local lights keep lamps
and emissive triangles in one reservoir as well), and the one kept gets the cell's one shadow ray. The blocks' rays still
find emissive surfaces, and share them by the power heuristic (Veach and Guibas 1995). With the pool off, as before.

A room with four 40 cm strips and a 6 cm red lamp in front of an alpha blended fence (lavapipe, 480x270, 5-pixel blocks):

| The fence | Before | Now | Fully traced (4 layers) |
| --- | --- | --- | --- |
| Mean light, of the traced | 0.36 to 0.54 | 0.82 to 0.84 | 1 |
| Blotches round a smooth fit, mean of 24 frames | 240 to 256% | 29 to 33% | 7.5% (150 frames) |
| Error to the traced | 99 to 109% | 40% | 0 |
| Frame time | 138 ms | 146 ms | |

The error left is the cells' depth, 0.6 m at the fence with the default near and far: the light is read up to a cell off the
surface, where lamps this close stand at another angle. With near 2 and far 12 it is 21%, and the mean 0.91. The old build
has the same dark and bright parts under its spots. Cells that already had a lamp trace no more rays than before; cells
with only emissive surfaces trace one more.

Not measured: the 4090's cost.

## Next, if it still costs much

- The sun and lamp rays: 3.4 ms of the measured frame. Sampling them for the fog's volume and this grid at once, as
  MegaLights does, or fewer cells.
