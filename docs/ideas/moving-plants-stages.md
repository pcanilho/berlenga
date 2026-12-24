# Raster: moving plants on Unreal's model (24 Dec 2026)

Related: [gpu-driven-plants.md](gpu-driven-plants.md), [plant-assemblies.md](plant-assemblies.md),
[visibility-buffer.md](visibility-buffer.md), [software-raster.md](software-raster.md).

Path tracing draws the meadow faster than raster (about 40 ms against 55): it cuts plants into levels per copy and
poses them once, while raster runs the wind on every vertex of every triangle it draws, twice, and hides plants
coarsely. Unreal 5.9's plants (skinned Nanite clusters, assemblies, wind per bone) differ from ours in these places.

| | Unreal 5.9 | Here today |
| --- | --- | --- |
| Wind | per bone in compute, shared by plants under the same wind; an own simulation only for up to 256 pushed plants a mesh | per vertex, shared terms per plant |
| Bounds | from the bones | tight box per pose, whole plant (`mesh_set_motion_bounds()`); a cluster adds a third of its longest side |
| Hidden plants | copy, part, then cluster, each against last frame's depth and again against this frame's; the footprint is read at under 4x4 texels | copy and part record, twice in the same way, but the footprint is read at 2 to 3 texels |
| Small triangles | software rasterizer into a visibility buffer | software rasterizer refuses MultiMeshes, parts and motion; visibility buffer refuses them too |
| Shading | once a pixel from the visibility buffer | depth prepass, then colour at equal depth |
| Far | voxel bricks where their error is lower | card levels, tree impostors |

Epic calls Nanite Foliage and Dynamic Wind experimental, and its docs give no frame times for them.

## Stages

Most to gain first. The savings are ceilings from one RTX 4090 run with and without plant motion (prepass 33.0 and
19.2 ms, sun shadows 12.7 and 5.3, whole frame 55.6 and 32.8), not forecasts; each stage has its own switch, the
same picture (flutter included), a memory line and a 4090 row.

| | Stage | Reaches | Switch |
| --- | --- | --- | --- |
| A | Wind once a frame per plant part, in compute | the 21 ms of per-vertex motion (14 prepass, 7 shadows) | its branch's |
| B | A finer test for hidden plants, in both passes of the prepass and in the colour pass | 17% of the meadow's prepass triangles (counted, below) | `rendering/gpu_driven/occlusion_footprint_texels` |
| C | Clusters for copies and parts: bounds from the posed part, cones and levels back on | triangles off screen, turned away or hidden inside a plant | `cluster_lod` |
| D | Copies and parts in the visibility buffer and the software rasterizer, motion vectors from the resolve | the colour pass, small triangles in the prepass | `visibility_buffer`, `software_raster` |
| E | Far form by error (bricks against the present cards) | what C leaves far away | to be set |

- A comes before D: the resolve runs `vertex()` for three corners a pixel, so with today's shader D loses (the count in
  [visibility-buffer.md](visibility-buffer.md) says so for this meadow).
- C and D share one barrier, larger than the wind: cluster jobs, visibility IDs and the software rasterizer know a draw
  and a triangle, not which copy or part. The ID needs a record, which C's entry list already has to carry.
- The path tracer keeps the same pose function throughout, so both renderers move alike.

## What the meadow's prepass draws

Counted on a software renderer at 1280x720 (`BERLENGA_MM_CULL_STATS=1`), so these are triangles, not times.

| | Triangles, M |
| --- | --- |
| Drawn by the prepass, before B | 20.4 |
| Drawn by the prepass, with B | 17.0 |
| In copies that show at least one pixel | 5.4 |

- With the per-pixel marks off, the colour pass keeps what the prepass drew. So the 11.6 M left are copies whose box is
  in view through gaps in the grass while no pixel of the plant is. No box test catches them, however fine.
- They lie at every distance: over half of the triangles are within 8 m, where a third of them are in copies that show;
  beyond 32 m almost none are. Few copies are at their coarsest level, and about three quarters of the triangles belong
  to copies with less than one triangle a pixel. So single plants are not too fine: the prepass draws some 22 triangles
  for each pixel of the screen because so many plants stand behind one another.
- So a far form (E) reaches at most the quarter that is finer than a triangle a pixel. The rest needs triangles that
  cost less when hidden, which is what A with D gives: posed once, then tested against the depth in compute.

## B in short

A box is hidden when its nearest depth is behind the farthest depth stored over its footprint. The level read has the
footprint at most two texels across, so with the texels it only touches the area read is up to four times a square's
footprint and more for a tall plant's, and one gap in it shows the plant. Reading a finer level (at most eight texels
across) covers little more than the footprint itself. The test stays exact in the safe direction, so the picture cannot
change. Checked with wind and a moving camera: eight frames of 6,000 plants are the same to the bit with 2, with 8 and
with the prepass test off. The price is up to 81 reads instead of 9 for a hidden box, while a visible one stops at its first gap.

Sources: Epic, [Nanite Foliage](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage) and
[Dynamic Wind for Nanite Foliage](https://dev.epicgames.com/documentation/unreal-engine/dynamic-wind-for-nanite-foliage-in-unreal-engine)
(5.9); Karis, [Nanite](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf)
(SIGGRAPH 2021); [Nanite deep dive](https://trickybitsblog.github.io/2024/04/20/nanite.html) (2024, the 4x4 footprint).
