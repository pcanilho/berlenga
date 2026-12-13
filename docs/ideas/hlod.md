# HLOD: far stand-ins per cell for any place

Status: built 29 Nov 2026 (modules/hlod, bench docs/bench/hlod); occluders and stored meshes (items 4 and 5) 30 Nov.
Far-ring step 5, docs/ideas/far-ring-occlusion-streaming.md.

## Why

A town, a castle or a city seen from across a 44 km bowl is thousands of separate meshes, each culled, sorted and
drawn into the view and into every shadow cascade. Plants and rocks already have far forms (`far_shell`,
`far_volume`, the rocks' far tier); anything else placed by hand or by a script does not. A first game built its own
with Blender scripts: one merged far mesh of its houses per 128 m cell from 800 m, one convex-hull shadow caster per
256 m cell from 1.1 km (where a shadow texel is a metre or more), scatters split into 128 m tiles, and hand-made
occluders. Those are general: any large place needs them, so they belong in the engine.

## What others do (primary sources read 29 Nov)

- **Unreal, World Partition HLOD** (Simplygon's UE5 HLOD page, documentation.simplygon.com/SimplygonSDK_10.4.199.0/ue5/concepts/hlod.html;
  Epic's own pages render by script and could not be read): actors pick an HLOD layer; a layer builds one stand-in per
  World Partition cell, by **instancing** (the same meshes, instanced), **merging** (one mesh, triangles kept: fewer
  draws), **simplifying** (merged, then reduced) or **approximating** (a new remeshed shell with baked textures).
  Layers can be parented into a chain, each level switching at its own distance. Switches hide with a dither
  (screen door), not alpha.
- **Simplygon, aggregation against remeshing** (simplygon.com/posts/369cb2bd-...): for a 300 px proxy, remeshing
  cut a cottage from 86,058 to 6,221 triangles with one new material; reduce-then-aggregate gave 28,529 and kept
  its 8 to 23 original materials with no new texture memory. Remesh wins on triangles; aggregation on memory and on
  keeping the look of shared materials.
- **Unity AutoLOD / HLODSystem** (blog.unity.com AutoLOD; github.com/Unity-Technologies/HLODSystem): an octree of
  LOD groups, each node's proxy the merged (and optionally decimated) geometry of what it holds; POLYGON City at a
  full view went from 7,658 batches and 17.9 ms CPU to 6 batches and 0.8 ms. HLODSystem's benchmark: draw calls to
  17%, triangles to 49%. Their cost is memory: HLOD meshes 600 MB against 30 MB of plain LODs, cut by a shallower tree.
- **Godot** (godot-docs tutorials/3d/visibility_ranges.rst): visibility ranges are the switch: a stand-in with
  `visibility_range_begin`, each original with `visibility_parent` set to it, hidden while the parent shows.
  Fade modes are alpha (forced transparency); Disabled switches with hysteresis.
- **meshoptimizer 1.1** (in the fork): `meshopt_simplify` with an error relative to the mesh's extent (or absolute
  with `ErrorAbsolute`), `Permissive` (collapse across attribute seams except protected vertices), `Prune` (drop
  small disconnected parts), `LockBorder`; attribute-aware simplification weights UVs about 10 to 100.

## Design

`HLOD3D`, a node over a place. On `bake()` it reads the static `MeshInstance3D` and `MultiMeshInstance3D` under it
(not skinned, not particles, not on `exclude_layers`) and builds, per level:

1. **Levels**, a parented chain as Unreal's layers: level 0 cells of `cell_size` (128 m) from `distance` (800 m);
   level 1 cells of twice that from four times the distance, built from level 0's meshes; more while
   `levels` asks. Each original hangs on its level-0 cell by `visibility_parent`, each level-0 cell on its level-1
   cell: Godot's own HLOD switch, so path tracing (which keeps raster's visibility ranges) and every pass see the
   same chain.
2. **The stand-in: reduce, then aggregate** (Simplygon's second pipeline), so the originals' materials and textures
   are kept and no texture is baked: per cell, every surface's triangles in the cell's frame, grouped by material,
   each group one surface, simplified by meshoptimizer to an absolute error from the switch distance: the error a
   pixel subtends there at the reference view (`error_pixels`, 1, at 2160 lines through 60 degrees: 0.46 mm per
   metre of distance, 0.37 m at 800 m), `Permissive` with seams protected, `Prune` for parts below it. A material
   with transparency or a shader stays as it is (its own group, simplified the same).
   **Reduce each source first** (9 Dec): each mesh is reduced once per level to half that error (in its own units, by
   its largest instance scale), and the merged cell spends the other half, so the total stays under the pixel. Cells
   are appended and built one at a time and freed after. Before this, a dense mesh placed many times (a forest merged
   without impostors: 1,500 trees of 5 M triangles) brought every source triangle into memory at once and the bake
   ran out of memory on a 96 GB PC. Unreal does the same two things: each HLOD actor is built from its own children
   alone (the World Partition builder builds one actor, one layer, or splits the build across machines), and merged
   layers take a source's reduced LOD rather than its full mesh; Simplygon's "reduce, then aggregate" is this order.
   Cloud forest (300 trees, 1.48 G source triangles): bake 45 s at 4.3 GB peak, where it was killed past 14 GB.
3. **Far shadows by hull** (the game's, after its measurement): from `shadow_hull_distance` a cell casts through the
   convex hulls of its originals instead (shadow-only, `ConvexHullComputer`), since a shadow texel there is a metre
   or more. Inside a level the stand-in casts through a shadow-only copy up to that distance and the hulls after it
   (the game's 128 m shells from 800 m with hull shadows from 1.1 km). Cutout, transparent and shader-material
   meshes keep their own shadow.
3b. **Instanced meshes wait a level** (`keep_instanced`, 16): Godot draws the copies of one mesh as one instanced
   call per material, so merging them per cell trades one draw for one per cell. Measured on 8 shared house kinds:
   merged from 800 m, draws at 1 km went 253 to 1,917 and render CPU up a third. A mesh placed that often joins from
   level 1, where its cells hold far more than they cost (Unreal's "instancing" layer type does the same job).
4. **Occluders** (`occluders`, on): one `OccluderInstance3D` per `cell_size` cell from the originals' opaque meshes
   of at least `occluder_min_size` (4 m), each simplified to `occluder_error` (0.1 m, Godot's own occluder bake) with
   its borders locked, so a wall's edge does not pull in and let light through (occluders must stay inside the
   visual mesh: Hill and Collin). MultiMeshes and cutout surfaces never occlude.
5. **Stored** (`bake_path`): each cell's stand-in, hull and occluder saved as a resource keyed by a hash of its parts
   (meshes, transforms, materials, error); `bake()` loads a cell whose hash matches instead of rebuilding it.

Switches use `VISIBILITY_RANGE_FADE_DISABLED` with a margin (hysteresis): fading is alpha in Godot, and opaque
surfaces never go to alpha in this fork. The switch distance holds the error under a pixel, so the step is not seen.

## Results (29 Nov, cloud, lavapipe, 960x540)

Town of 4,000 houses (790 triangles, 3 to 4 materials each) and 256 lamp tiles over 2 km; bake 6 to 8.5 s;
triangles 3.74 M, level 0 (128 m from 800 m) 1.22 M, level 1 (256 m from 3.2 km) 0.19 M, hulls 0.33 M.
Each house its own mesh (as a kit merged per house gives), CPU = render setup plus measured render CPU:

| camera from centre | objects off / on | shadow primitives off / on | CPU ms off / on |
|---|---|---|---|
| 200 m  | 4,574 / 2,676  | 1.97 M / 0.83 M | 16.5 / 10.1 |
| 1 km   | 9,848 / 3,908  | 5.01 M / 1.20 M | 47.8 / 14.9 |
| 1.6 km | 12,724 / 3,600 | 5.03 M / 1.01 M | 50.7 / 13.9 |
| 5 km   | 13,211 / 577   | 0.04 M / 0.02 M | 36.2 / 2.3  |

Frames: with every house inside 800 m byte-identical; otherwise at most 0.03% of pixels differ at all (thin
silhouette pixels). 8 shared kinds with `keep_instanced` 16: 200 m and 1 km as without HLOD, 5 km 5.2 to 2.4 ms.
Path traced at 1 km: stand-ins differ only by noise (8 px blocks: far band 3.5, near originals 2.4, no bias); the
path tracer keeps raster's switch (objects 11,099 to 3,937).

Occluders at street height (3 m up, same town, HLOD and occlusion against neither; frames byte-identical):

| camera from centre | objects off / on | shadow objects off / on | CPU ms off / on |
|---|---|---|---|
| 300 m | 5,249 / 300   | 7,865 / 3,047  | 16.3 / 7.1  |
| 1 km  | 9,835 / 1,867 | 17,425 / 3,875 | 35.9 / 11.2 |

Stored: the second bake loads all 636 cells (15.0 to 10.4 s; the rest is gathering and hashing the parts).

## Tests

A bench of a generated town (a few thousand box houses on terrain, a few materials): frames at 100% crop with
HLOD on and off, near (all originals) byte-identical, far within the pixel error; draws, primitives and cull time at
200 m, 1 km and 5 km; bake time and memory. Then the game's city by its own numbers (houses 128 m from 800 m,
hulls 256 m from 1.1 km) against its own tool's.
