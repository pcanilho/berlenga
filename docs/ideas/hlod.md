# HLOD: far stand-ins per cell for any place

Status: design, 29 Nov 2026. Approved to build (far-ring step 5, docs/ideas/far-ring-occlusion-streaming.md).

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
3. **Far shadows by hull** (the game's, after its measurement): from `shadow_hull_distance` a level's casters cast
   through the convex hulls of its originals instead (shadow-only, `ConvexHullComputer`), since a shadow texel there
   is a metre or more; trees and anything marked `hull_shadow = false` keep their own.
4. **Occluders**: optional, one `OccluderInstance3D` per cell from its closed, opaque, large surfaces (Godot's
   occluder bake), so the cells occlude one another and what stands behind them.
5. **Stored**: meshes saved to `bake_path` (a resource per cell) so a scene loads them instead of rebaking;
   `bake()` rebuilds only the cells whose inputs' hash changed.

Switches use `VISIBILITY_RANGE_FADE_DISABLED` with a margin (hysteresis): fading is alpha in Godot, and opaque
surfaces never go to alpha in this fork. The switch distance holds the error under a pixel, so the step is not seen.

## Tests

A bench of a generated town (a few thousand box houses on terrain, a few materials): frames at 100% crop with
HLOD on and off, near (all originals) byte-identical, far within the pixel error; draws, primitives and cull time at
200 m, 1 km and 5 km; bake time and memory. Then the game's city by its own numbers (houses 128 m from 800 m,
hulls 256 m from 1.1 km) against its own tool's.
