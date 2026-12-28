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
| Hidden plants | copy, part, then cluster, each against last frame's depth and again against this frame's; the footprint is read at under 4x4 texels | copy and part record, twice in the same way, but the footprint is read at 2 texels |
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
| C1 | Each part (a shrub's shoot, a bamboo's twig) tested on its own, not with its whole plant | 10.3 of the 20.5 M are plants made of parts; about half of a plant's boxes are hidden at that size (counted, below) | `rendering/gpu_driven/part_culling` |
| C2 | Clusters with only the room their motion needs, for the plants heavy enough to have them (4,096 triangles a level) | with C1, 7.4 M triangles left in the meadow's depth pass (counted, below) | `cluster_lod` |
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
with the prepass test off. The price is up to 64 reads instead of 4 for a hidden box, while a visible one stops at its first gap.

## C1 in short

Counting only, each plant's box was cut into pieces and the pieces tested in the same frame (20.5 M triangles): 2x2x2
pieces leave 14.9 M, 4x4x4 pieces 10.3 M. Plants made of parts hold half of it, and their parts are pieces of that size
already, 13 to 850 a plant with 8 to 300 triangles each. So the parts come before clusters, as Nanite tests an assembly's parts before
their clusters.

After a record cull a compute pass takes every part of the records it kept: 64 to a workgroup, each command given its
run of workgroups and as many list slots. A part's box is its mesh's rest box grown by the motion its mesh declares, posed
by its record and its owner's. What shows goes to the front of the command's slots; what last frame's depth hides goes
to the back, and phase 2 of the prepass tests it again against this frame's with the parts of the records phase 2 adds. The
draw is one instance a listed part: the top bit of its first instance says so, and the vertex stage reads the part's own
index from the list. A command that finds no room draws every part, as before.

- Memory: 260 bytes a workgroup, at most 131,072 of them (8 M parts, 34 MB), plus 64 bytes a draw command.
- Only parts that declare their motion: a tree's or shrub's shoots, whose leaves flutter by at most a third of a leaf.
  They then also lose the margin of a third of the plant's longest side that their records had.
- Bamboo twigs bend with their culm, by the lean A works out once per plant. A culm is one organ on the plant's own foot,
  so its state holds the whole lean, the sway's phase included, and the cull turns a twig's box by the angle its vertices
  turn by (`RenderingServer.mesh_set_part_lean()`). The box grows only by what its leaves do: turning about their own
  bases, and growing with distance. A plant that a body, a rut, snow or fire shapes draws all its twigs. With only the
  sway's envelope known, a twig 8 m up would need up to half a metre of room, more than its own size.
- Counted in the meadow (1280x720, depth pass, million triangles): 17.3 with whole plants, 13.4 with shoots tested, 11.2 with
  bamboo twigs too.
- Not built: clusters for lighter plants. Every level from 256 triangles on by clusters, with no room at all for motion (the
  best case), leaves 6.8 M triangles against 7.4 M: 8%, for half as many cluster tests again. What is left mostly shows.
- Counters: `parts_tested`, `parts_drawn` and `parts_uncut` in `RenderingServer.get_perf_feature_counters()`, and for the
  shadow maps `shadow_parts` and `shadow_parts_tested`. `parts_uncut` has to be 0 (tools/perf_reach.json).

### The same test in the shadow maps

Setting `rendering/gpu_driven/part_culling_shadows` (on). A shadow view's records were already tested against its planes
and, in the sun's masked cascades, against where the camera sees anything their shadow can fall on (Bittner et al. 2011,
[Shadow Caster Culling for Efficient Shadow Mapping](https://www.cg.tuwien.ac.at/research/publications/2011/bittner-2011-scc/);
Unreal's Virtual Shadow Maps do the same per cluster with a receiver mask, on by default since 5.7). Each part of the
records kept now takes the same two tests. Parts have one job per cascade, so a part is tested against one view.

- The shadow views' lists take the place of the prepass's, which has drawn by then, so the memory is the same.
- After the shadow maps the colour pass tests the camera's parts again and leaves the shadow views' commands alone.
- A cached layer has no mask (it serves later views): there only the planes cut.
- Checked: 24 shrubs, 3 hazels and 10 bamboos in wind among walls, under a sun and an omni lamp, eight camera places, each
  drawn off, on and off again with time stopped. On differs from off by at most 5 of 230,400 pixels, off from itself by at
  most 15, with and without cached cascades. With 180 plants the parts' shadow triangles fell from 13.4 to 8.1 million.

Sources: Epic, [Nanite Foliage](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage) and
[Dynamic Wind for Nanite Foliage](https://dev.epicgames.com/documentation/unreal-engine/dynamic-wind-for-nanite-foliage-in-unreal-engine)
(5.9); Karis, [Nanite](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf)
(SIGGRAPH 2021); [Nanite deep dive](https://trickybitsblog.github.io/2024/04/20/nanite.html) (2024, the 4x4 footprint).

## D for the camera: colour after a compute depth pass

**State (24 Dec).** The colour half is built, with today's hardware depth pass writing the IDs: PR 894, setting
`rendering/forward_clustered/visibility_resolve_multimesh`, off until the 4090 has timed it, and PR 911 for the shared
corners. The compute depth pass for the camera comes after as a second source of the same IDs. What changed from the parts
below is said in each; the details are in [visibility-buffer.md](visibility-buffer.md), phase 3.

The sun's shadow maps draw moving plants in compute ([software-raster.md](software-raster.md)). The camera's depth pass can
take the same code, but its depth no longer matches the hardware's to the bit: about 1 pixel in 15,000 differs. The colour
pass tests for equal depth, so it needs another way to know which plant shows.

### Counted (24 Dec, meadow, 1280x720, software renderer, `BERLENGA_VIS_STATS=1` and `BERLENGA_MM_CULL_STATS=1`)

| | |
| --- | --- |
| Pixels of moving plants | 543 k of 603 k with geometry |
| Triangles the colour pass draws, GPU-culled copies, visible records only | 4.4 M |
| Triangles in the depth pass, the same copies | 11.0 M (clusters were still building in this short run) |
| Shading lanes for each plant pixel | 2.14 |

From these, runs of `vertex()` for the plants' colour (an estimate: 1.74 vertices a triangle, counted earlier):

| Way | `vertex()` runs | `fragment()` lanes |
| --- | --- | --- |
| Today: draw the visible records again | 7.7 M | 1.16 M |
| Visibility resolve as built: each lane poses all three corners | 3.5 M | 1.16 M |
| Resolve, corners shared in the quad: lanes 0 to 2 pose one each | 0.9 M (1.2 M as built: the fourth lane's run is idle) | 1.16 M |

The most any of this can save is the opaque pass: 2.9 ms on the 4090 (A34, 1920x1080), plants and all else together. The
depth pass is 15.3 ms there, so that comes first and the colour must only not get in its way.

### Ways to colour what compute drew

| Way | Gain | Cost |
| --- | --- | --- |
| Shade from the record: the depth word carries an ID, a resolve poses the triangle and runs the material (Unreal) | exact by construction, about a ninth of the `vertex()` runs | a list of visible clusters, materials compiled for it, MultiMesh in the resolve |
| Draw the visible records again, depth test not equal but nearer or same, compute depth moved back a little | no new material code | pixels that only compute covers keep no colour and need a repair |
| Use compute depth for culling only, then a hardware depth pass of the visible records | exact, simple | poses the plants three times |

**Pick: shade from the record.** It is what Unreal does, and the only one with no repair step. The earlier note
([visibility-buffer.md](visibility-buffer.md)) kept plants out of the resolve because each pixel would run the wind for three
corners. The count says that is still less than half of what the second draw runs.

### Parts

1. **ID.** 64-bit word: depth above, ID below. 25 bits visible cluster, 7 bits triangle, as Nanite. Each workgroup appends
   its copies to a list: draw, record, meshlet. 8 bytes an entry; the size is to be counted before it is built.
   *Built without the list: the ID names the element, the record with its part or cluster, the LOD band and the triangle.*
2. **Hardware triangles** (too large, or crossing the near plane) are drawn from the posed list, so they write the same ID.
3. **Resolve.** The one that exists (`visibility_resolve_inc.glsl`) reads the ID's list entry in place of an element, sets the
   instance the hardware would have given and runs the unchanged vertex stage.
4. **Shared corners.** All four lanes of a quad shade the same triangle at a time, so three of them pose a corner each and
   `subgroupQuadBroadcast()` hands the results round. Helper lanes must take part: `VK_KHR_shader_quad_control` (full quads)
   with `VK_KHR_shader_maximal_reconvergence` promises that. Without them, each lane poses all three, as now. Terrain, which
   the resolve already draws, gains from this too and can prove it first. *Built without the extension: quad subgroup
   operations are enough, and each pixel finds its corner by its place in the block.*
5. **Motion vectors** come from the resolve, both poses there and one pose in the depth pass, as the colour pass does now
   (step 3i in [gpu-driven-plants.md](gpu-driven-plants.md)).
6. **Equal depth** goes away for these plants: the resolve tests the ID. The emitted depth serves everything after.
7. **Left to the hardware**, depth and colour both: discard, alpha, stencil, MSAA, more than one view.

Order: the 64-bit word and the visible list come with the camera's compute depth pass, then 3, 5 and 6 together, then 4.
A switch for the whole, a counter for the pixels shaded from records, and pictures against the hardware path at 100% crop.

**When.** After a 4090 time with the per-shoot tests and clusters (C1, C2) and the shadow maps' compute pass. If compute does
not win in the shadow maps, it is not taken to the camera. No GPU time backs this section yet.

Sources: Epic, [Nanite Foliage](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage) (5.9) and Nanite GPU
Driven Materials (GDC 2024); Karis, [Nanite](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf)
(SIGGRAPH 2021, the ID's bits); Schuetz and others, CuRast (EGSR 2026); Khronos,
[VK_KHR_shader_quad_control](https://docs.vulkan.org/features/latest/features/proposals/VK_KHR_shader_quad_control.html).
Sharing corners across the quad is our own step; no engine was found that documents it.
