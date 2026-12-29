# Grass: procedural blades with wind, trampling and path tracing

Research note, 10 Nov 2026, written before any code. Prompted by a Godot grass addon shown on
r/godot (wind, blades that sway when something walks through them). The question: should the
engine have its own grass, and what should it be at open-world scale and under path tracing?

## What the engine has today

- No grass node. Grass would come in as a MultiMesh with a wind vertex shader.
- That already traces. A displacing `vertex()` is a capture (`displaced-hit-varyings.md`): the
  raster pass writes moved positions and the BLAS is built over them. A MultiMesh under
  `multimesh_merged_blas_max_triangles` (65,536) gets one merged BLAS with fast-build and
  allow-update flags, so wind costs a refit, not a rebuild.
- `RTDynamicScheduler` ranks captured items by visibility and spends a per-frame budget
  (1.5M refit triangles, 500k build triangles, 2000 operations). What misses the budget holds
  its last pose for up to 30 frames.
- Opacity micromaps (`opacity-micromaps.md`) make alpha-cut cards cheaper, but every hit on a
  card still has an alpha test. Real blade geometry needs none.
- Instancing: persistent slots and MultiMesh ranges (`instanced-forests.md`). Animated grass is
  left on the per-frame path there.
- Wind: `WeatherMap3D` publishes `weather_wind_map`, `weather_gusts`, `weather_map_rect` and
  `weather_wind_info` as global shader uniforms and `get_wind_at()` on the CPU. Cloth, hair and
  water already read it.
- Contact: the PhysX module knows every body; nothing turns that into a field grass can read.
- `RenderingServer.multimesh_get_buffer_rd_rid` and `multimesh_get_command_buffer_rd_rid` let a
  compute pass fill a MultiMesh and its indirect draw count on the GPU.

## Published methods

- **Ghost of Tsushima** (Wohllaib, GDC 2021). Blades are generated on the GPU each frame per
  tile from artist-painted grass type and density maps; nothing is stored per blade. Each blade
  is a cubic Bezier strip (15 vertices near, 7 far) with per-blade height, width, facing, bend
  and a clump id from Voronoi cells so neighbours lean together. Blades seen edge-on are widened
  in view space so the field never looks thin. Far away, density drops and blades widen to keep
  coverage. Wind is a scrolling 2D noise read per blade; the same wind drives trees, particles
  and clouds (Rockenbeck, GDC 2021). Shading: base-to-tip colour, a rounded normal across the
  width, height AO, specular and back-lit translucency.
- **Jahrmann and Wimmer, Responsive Real-Time Grass Rendering for General 3D Scenes**
  (I3D 2017). Each blade is a quadratic Bezier with three control points kept as state on the
  GPU. A compute pass applies gravity, a recovery force toward the rest shape (stiffness), wind,
  and collisions with spheres, then corrects the length. Trampled grass stays down and springs
  back over time. Culling by orientation, frustum, distance and occlusion; tessellation by
  distance.
- **Horizon Zero Dawn** (van Muijden, GDC 2017). GPU procedural placement: density comes from
  rules over terrain data (height, slope, wetness, roads), evaluated in tiles around the camera.
  This is the open-world answer to "where does grass grow" without storing instances.
- **Crysis** (Sousa, GPU Gems 3 ch. 16). Vertex-shader bending in layers (main bend, detail
  flutter) driven by vertex colours; CryEngine later added "touch bending" from physics contact.
- **Unreal Engine.** PCG or the foliage tool places instances; wind and interaction are World
  Position Offset. Under hardware ray tracing WPO needs "Evaluate WPO" and a per-frame dynamic
  geometry pass, the same capture we do. NVIDIA's RTX Mega Geometry foliage preview (GDC 2026)
  uses cluster BLASes and partitioned TLAS for millions of animated foliage elements.
- **Unity HDRP.** Terrain detail meshes with wind; the path tracer does not see vertex
  animation.

### Godot addons (code read)

- **SimpleGrassTextured** (IcterusGames, MIT). Alpha-cut cards in a MultiMesh painted onto a
  StaticBody3D. Wind is a vertex offset from a scrolling noise texture and global uniforms.
  Contact: an orthographic camera follows the player and renders "collider" meshes on render
  layer 17 into SubViewports (distance, motion, normal, two blur passes); the grass shader reads
  that displacement around the player only. Good result, but one player, viewport passes, cards
  (alpha test under path tracing), CPU placement.
- **GodotGrass** (2Retr0, MIT). A Ghost of Tsushima study: blade meshes in MultiMesh tiles,
  clumping from cellular noise, view-space widening, scrolling Perlin wind with domain warp,
  tile LOD by density and mesh swap. The README notes visible LOD pops and that CPU placement is
  the limit; it suggests compute placement.
- **Terrain3D** instancer. Hand-painted MultiMesh per region cell, transforms stored on disk.
  Fine for props, heavy for grass across kilometres.

None of the addons reads a shared wind field, handles many movers, scales past a level, or was
designed for a path tracer.

## Path tracing

Moving blades mean BLAS work every frame. Options, cheapest first:

1. **Capture and refit per tile** (exists). Tiles of at most 65k triangles become merged BLASes.
   Near tiles refit each frame inside the scheduler budget; far tiles hold their last pose. A
   field of 100k near blades at 13 triangles each is 1.3M refit triangles, about the whole
   current budget, so the near radius and blade LOD must be tuned on the PC.
2. **Geometry, not cards.** Blades as thin triangle strips need no any-hit shader and no
   micromap. This matters more than the refit cost: foliage alpha tests are the most expensive
   part of a trace.
3. **RTX Mega Geometry** (`VK_NV_cluster_acceleration_structure`, partitioned TLAS). Blade
   clusters built from templates each frame, built far faster than a refit. NVIDIA only, needs
   the PC; already queued as a separate item.
4. Linear swept spheres (RTX 50) suit round strands, not flat blades. Not for grass.

Detail rule: path tracing must show the same blades as raster. The traced geometry is the
captured raster output, so near grass matches exactly. Held far tiles lag in pose, not in
detail. Blades thinner than a pixel need DLSS RR to resolve them; this must be checked at 100%
crop against raster.

## Proposed design: `GrassField3D` (new module `modules/grass`)

1. **Generation on the GPU.** Tiles in rings around the camera. A compute pass fills each tile's
   MultiMesh buffer and indirect count from a density and type map: either its own painted
   texture, Terrain3D's control map read by name when installed (never bundled), or rules over
   height and slope (Horizon). `TerrainDeformer3D` carves and flattens remove grass where they
   cut. Blades are seeded by world position so a tile regenerates the same field and LOD changes
   thin it instead of reshuffling it (removes GodotGrass's pops).
2. **Blade shape and shading** as in Ghost of Tsushima: cubic Bezier strip, clumping, view-space
   widening, LOD by vertex count and density. Material uses the engine's back lighting and
   transmission so path traced grass glows against the sun the same way raster does. Wetness
   from the weather state darkens and adds a specular sheen.
3. **Wind** from `weather_wind_map` and `weather_gusts` only, with a per-blade flutter term, as
   cloth and hair already do. No second wind.
4. **Contact: a trample field.** A small texture around the camera (for example 64 m at 12.5 cm)
   holding bend direction and amount. Each frame a compute pass splats every PhysX body and
   character capsule near the camera into it, then relaxes it toward zero with a damped spring.
   That is Jahrmann and Wimmer's recovery force applied per texel instead of per blade, so
   blades stay stateless (they are regenerated) while trampled paths persist and spring back.
   Any number of movers, no SubViewports, no render layer.
5. **Path tracing** through the existing capture and refit path, tiles sized under the merged
   cap, with a `pt_animated_radius` past which tiles hold their rest pose. Mega Geometry later.

Stages, one PR each: (1) generation, blades, LOD, wind, raster; (2) trample field from PhysX;
(3) path tracing tuning plus a bench scene (`--grass`); (4) Mega Geometry when the PC is back.
GPU timings and the PT/raster crops need the PC; the cloud can build and run Lavapipe checks.

## What we built (stage 2.1)

`GrassField3D` in `modules/vegetation` (next to placement, which shares the rules), not a new
module. Two changes from the plan above, both measured:

- **Blades are generated on the CPU, per tile.** A tile of 8 m at 60 blades/m2 builds in about
  0.25 ms, and tiles are rebuilt only when the camera crosses into new ones (12 a frame at
  most), so a GPU pass buys nothing yet and the CPU path keeps every blade visible to the path
  tracer through the normal MultiMesh capture. The GPU fill (gap 1 made it visible to the path
  tracer) is the route if far denser fields need it.
- **Quadratic, not cubic, Bezier**: with four segments a quadratic already bends smoothly, and
  its length can be kept exactly by Jahrmann and Wimmer's correction, so blades do not stretch
  in strong wind.

What it does:

- Blades on a jittered world grid seeded by position hash, grouped into clumps
  (`clump_size`) that share height, lean and dryness, as in Ghost of Tsushima (each blade faces its
  own way, see "Which way blades face"). The same
  ground always grows the same blades.
- Rules from a `PlantSpecies` over a `TerrainDataMap3D` (slope, wetness, water depth, distance
  to water), the same rules as placement. No blades under water by default.
- LOD by rank: at 25, 50 and 75% of `radius` a tile keeps 1/2, 1/4 and 1/8 of its blades (the
  blades with the lowest rank, so thinning never reshuffles) and widens the kept ones by
  1/sqrt(keep) so coverage holds.
- Wind from `WeatherMap3D` (`weather_wind`) when a weather map is present, else
  `fallback_wind` with travelling gusts; a per-blade flutter on top. One wind for grass, cloth,
  hair and water.
- Shading: base to tip gradient, some dry tips (`dryness`), darker roots, back lighting, and the
  Lagarde wetness of gap 5 from the weather map (porosity 0.25: blades are waxy).

## Results (stage 2.1)

Bench `docs/bench/grass --test` (rolling hills, a pond, radius 40 m, tiles 8 m): 83,408 blades
in 97 tiles; near density 60/m2 within range, the far ring thinned by LOD, no blade under
water, the same field on a second build, and a camera move of one tile rebuilt 58 tiles in
14 ms (spread over frames by `max_tiles_per_frame`).

Raster and path traced frames of the field match at 100% crop (mean difference 10 of 255,
mostly the path traced soft shadows under the blades and the wind pose at capture); path
tracing keeps every blade, the dry tips and the clumps. Media: grass-field.jpg (raster and path
traced), grass-wind.gif (raster, gusts travelling downwind).

Cost: CPU build as above, nothing per frame on the CPU except the tile check; one MultiMesh
draw per tile. GPU timings and the path traced cost on hardware wait for the PC.

## Trample field (stage 2.2)

As planned in point 4 above: a bend field around the camera (`trample_size` 32 m,
`trample_resolution` 128, so 25 cm texels), world aligned so it scrolls with the camera without
smearing. Each texel holds a bend vector (direction and amount, 0 to 1) in world xz.

- **Movers**: every `Node3D` in the group `trample_group` (default `grass_trample`) whose
  underside is within the grass. Its radius and half height come from the meta
  `trample_radius`, else its first `CollisionShape3D` (sphere, capsule, cylinder or box), else
  `trample_radius`. So PhysX bodies, characters and props join by being in the group, with no
  extra setup. Scripts can also press it with `add_trample()` (footsteps, a landing).
- **Pressing**: full bend under the mover, fading over its rim; blades fall away from the
  mover and forward along its motion (Jahrmann and Wimmer 2017). A texel keeps the stronger of
  its current bend and the new one, so passing twice does not over-bend.
- **Recovery**: the bend relaxes with a half-life (`trample_recovery`, 6 s), Jahrmann and
  Wimmer's recovery applied per texel, so trails persist for a while and stand back up.
- **Blades** read the field at their root and lay down along it in place of the wind; the
  length-preserving bend keeps them from stretching. No per-blade state, so tiles can still be
  rebuilt at any time.

**What the path tracer sees of it** (24 Dec 2026). The map follows the camera a texel (25 cm) at a time, and every plant's
`vertex()` reads its globals, so each step used to make every resting plant ask for its traced geometry again. On the 4090
a walk through the bamboo meadow froze for two frames of 300 to 400 ms, only ever at those steps, with nothing pressed (a 4090
run has yet to confirm the cure). Now:

- a map that holds no press is not sent again when it moves: it reads zero wherever it lies;
- what changed is compared where it lies in the world, so a move alone redraws no cached shadow;
- the plants' globals always name one texture, filled by one field at a time (`VegetationMotionBound::publish_bend_map`):
  of the fields that hold a press the one with the tallest blades, then the largest map, whatever their order in the
  tree. Each weighs a body by its own blades, so a lawn and a meadow hold different prints of it;
- a map a steady current holds is sent once, and a field gives the globals back when it stops processing;
- the globals reach only where there is a press (`RenderingServer.global_shader_parameter_set_region`), so a walker's
  trail wakes the plants beside it and no others;
- the plants and tiles whose kept shadows are drawn anew are those near a texel that changed (`BendMapMarks`, 1 m squares,
  29 Dec), and no longer all within the rect round every change. Beside water that rect was the whole map in every frame: a
  press on the edge of a map that moves is read from the opposite edge too. Walking the valley slope past its streams (700
  frames): 120 plant cells a frame for 1,010, 33 squares of 1,131. `test_bend_map.h` moves and presses a map at random and
  wants a mark wherever a filtered, repeated read differs. Counter: `plants_pressed_anew`. Not timed on a 4090.

Bench `docs/bench/trample_walk`.

CPU, not compute: 16,384 texels relax and upload (half floats, 64 KB) in 0.13 ms a frame on the
cloud CPU, and only the group scan once every texel is upright. A compute pass is only worth it for
much larger or finer fields.

Bench `docs/bench/grass --test`: flat (bend 1.0) under a parked ball, bent away from it at its
rim, untouched 3 m away, back to 5% after 2 s at a 0.5 s half-life, and nothing pressed by a
ball held above the grass. `--trample` rolls a ball and walks a capsule through the field
(grass-trample.gif). The path traced frame keeps the trails: the bend is the same vertex
shader the path tracer captures.

## A full carpet (stage 2.3)

Paulo, after the first shots: too sparse, the blades too thin and tall to act as a carpet.
A real meadow holds hundreds to thousands of shoots a square metre; no game draws that. How
the published fields read as full:

- **Ghost of Tsushima** (Wohllaib, GDC 2021): blades seen edge-on are shifted in view space so
  they never thin to a line, and their normals are tilted outward so a flat blade shades as a
  rounded one; height and type vary per tile from textures; flowers and pampas grass are
  separate instanced meshes placed in the same tiles; far tiles fall back to a texture on the
  ground.
- **Horizon Zero Dawn** (van Muijden, GDC 2017) and **Far Cry 5** (Carrier, GDC 2018): ground
  cover is several layers placed in order, short dense plants under taller ones, each with its
  own density graph.
- **Unreal Landscape Grass Types** and the **Witcher 3** / **Red Dead Redemption 2** fields: the
  terrain's own layer under grass is painted the grass's colour, so the gaps read as thatch.

What we added:

- `GrassField3D.view_facing` (0.6): edge-on blades widen across the view.
- `GrassField3D.blade_segments`: a second field with one-segment blades, short and wide, at
  about 300 a square metre out to 14 m, is the undercoat (a quarter of the vertices per blade).
- Ground tint: the field publishes its coverage (the rules over the data map) and
  `ground_tint` as `grass_ground_*` globals; `GrassField3D.get_ground_shader_code()` gives the
  terrain shader `grass_ground(world_pos, albedo)`. Past the blades' range the ground keeps the
  grass colour, as in Ghost of Tsushima's far tiles.
- `PlantSpecies` patches (`patch_scale`, `patch_cover`, `patch_seed`, `patch_invert`): value
  noise keeps a species to patches. Tall grass grows in patches, clover in the exact complement,
  flowers in drifts, all through the existing placement. `PlantSpecies.visibility_range` drops
  small ground cover by distance.

Bench `docs/bench/grass` (layers on by default, `--layers=0` for the single field): tall grass
55 blades/m2 inside its patches, undercoat 286/m2 near, nothing under water, clover only
between the tall patches (347 of 55,163 inside one, on its soft edge), 7,499 flowers. Clover
and flowers place in 72 ms once. Frame time on the cloud CPU rasteriser, close view: 238 ms
against 217 ms for the single field (+10%), 123,078 blades against 79,992. GPU timings wait for
the PC. Media: grass-carpet.jpg (before above, after below), grass-carpet-pt.jpg.

## Blade detail (stage 2.4)

The wide meadow shot showed the carpet, not the plants on it: one flat green, wide single-triangle
blades and a pale soil between them. What the published grass does about that:

- **Colour at several scales.** Ghost of Tsushima varies colour per clump and over the field; Horizon
  Zero Dawn and CryEngine (Kingdom Come: Deliverance 2) tint vegetation from a large-scale colour map.
  GrassField3D now drifts each blade towards a yellower or a bluer green by two octaves of world noise
  (about 9 m and 2 m) plus a per-blade term, with a value jitter of about 20%. `color_variation`
  (default 0.5) scales it; 0 gives the old single colour.
- **Thatch.** Real swards carry dead blades from the root, not only dry tips. A third of the
  `dryness` fraction is now straw from the root.
- **Monocot leaf detail.** A lighter midrib and faint parallel veins across the blade, faded out by
  `fwidth` once a blade is under a few pixels wide, so far blades do not shimmer.
- **Blade outline.** Edges stay nearly parallel and taper near the tip (width `1 - 0.9 t^2`) instead of a
  linear wedge.
- **Bench carpet.** The undercoat in `docs/bench/grass` is now two-segment blades, 2 cm wide at
  640 /m² (was one triangle 4.5 cm wide at 320 /m²), over a darker soil tint: under a dense sward the
  soil sits in the blades' shade, so it should read darker than the blades, not lighter.

Cost on the CPU rasteriser (lavapipe, 1280x720, meadow with all species): 517 ms before, 610 ms after;
almost all of it is the doubled undercoat. The shader changes alone are a few ALU ops per fragment.

## Hiding the ground (stage 2.5)

Paulo, 10 Nov: in KCD2 and Star Citizen's Nyx the floor is never seen through the vegetation; ours
showed gaps. What the published work does is not more blades alone but making the ground the base
of the grass:

- Serious Sam 4 (Croteam, GDC 2019, "4 Million Acres"): blades are true geometry, "albedo colored
  from the floor", the floor material matched to the grass, a per-blade ambient shadow on the floor,
  and several density grids overlapped; a separate material set inside forests.
- Ghost of Tsushima (GDC 2021): normals tilted outward keep the field full; far grass becomes
  artist-authored textures.
- Star Citizen Planet Tech v5: the terrain shader colours the ground from the vegetation that is not
  loaded yet, so the ground already reads as grass before the blades appear; ground layers are
  bedrock, soil, then surface items (leaves).

What we built:

- `get_ground_shader_code()` now gives `grass_turf()`: the sward's root colour (`ground_tint`),
  tinted by the same colour patches as the blades (one shared function, so blade and floor agree
  everywhere), streaks of matted blades along a slowly turning direction, and dark thatch from the
  grass's `dryness` and `dry_color`. `grass_ground(world_pos, albedo)` keeps its signature and now
  mixes the soil to that turf where grass grows. New globals: `grass_ground_dry`, `grass_ground_params`.
- Bench: a third, very short and dense grid near the camera (`Turf`: 1600 /m², 3 to 7 cm, 5 m
  radius), as Serious Sam 4 overlaps grids.

Cost on the CPU rasteriser (1280x720 meadow): turf ground 610 to 595 ms (free, within noise); the
near turf grid 595 to 1033 ms. The grid's real cost needs the GPU bench (about 125k extra
one-triangle blades): on lavapipe every blade is CPU work. The ground alone removes the pale gaps;
the grid fills the nearest metres.

## Outer band (no edge at the radius)

Before: tiles were built out to `radius` and stopped, so the field ended in a hard line (the
valley scene's 40 m). Ghost of Tsushima (Wohllaib, GDC 2021) and Horizon Zero Dawn (van Muijden,
GDC 2017) thin blades out per blade, not per tile, and colour the terrain like the grass so the
field reads to the horizon.

- Blades: from 60% of the radius to just inside it, each blade drops out at its own point in a
  set order and shrinks to nothing (`fade_band` in the blade shader, set from the field's
  centre each update). The last blade is gone before the outermost tiles end.
- Ground: over the same band `grass_ground()` turns the ground under the grass to the blades'
  own colour seen from a distance (`grass_ground_far`: base to tip, some dry, darkened by the
  sward's self shade), fully covering, so beyond the blades the ground is the field's colour.
  The band is a global (`grass_ground_fade`), published by the widest GrassField3D, so a near
  undercoat field does not pull it in.
- Cost: one distance and a smoothstep per blade vertex; nothing on the CPU.


### Even thinning (blue-noise ranks)

A hash per blade gave white noise: as a level or the band thins the grass, survivors bunch into
clumps with bare gaps. Which blades a coarser level keeps now comes from a 64 x 64 blue-noise
rank mask (void and cluster, Ulichney 1993; built once at start, tens of milliseconds), turned or mirrored
per 64-cell block so it does not repeat. Every threshold of such a mask keeps an even spread, so
both the distance levels and the outer band (which drops blades in the order of their rank within
the coarsest level, `INSTANCE_CUSTOM.w` integer part) thin evenly. An R2 dither (Roberts 2018) was
tried first: even, but on the blade grid it shows diagonal rows. No cost per frame; the blade
count per level is unchanged.

## Sun and shade

Leaves acclimate to the light they grow in (Lichtenthaler 2007): shade leaves carry more
chlorophyll per area and less carotenoid, so they are darker and bluer green; sun leaves are paler
and yellower. Grass under shade stretches and flops (shade avoidance, Franklin 2008).

The light a plant grew in is (1 - crown shade) x slope exposure, where exposure is the climate
map's shortwave over its map mean, clamped to 0.3..1.5 (1 without a climate). It is fixed when the
plant is placed, so it costs nothing per frame:

- ground plants carry it in the fraction of INSTANCE_CUSTOM.y (the range keeps the whole metres);
- grass blades in the integer part of INSTANCE_CUSTOM.z over 4 (the rest lean stays below 4);
- shared shader `vegetation_light_tint()` (vegetation_light.h): shade towards x(0.72, 0.85, 0.84),
  full sun above 1.0..1.3 towards x(1.12, 1.05, 0.74). Light 1 (open flat ground) is unchanged.
- grass height x(1 + 0.35 shade - 0.15 sun), lean x(1 + 0.8 shade); shade keeps grass green
  (its dry share falls by up to 70%), a sunny slope adds a quarter.
- only leaves and stems respond; petals, litter, twigs and dead (worn) tissue keep their colour.

## GPU grass (research, stage 3)

Paulo's pick, 11 Nov: denser grass for the same cost, as Ghost of Tsushima does it. Research
before code.

### What the published games do

- **Ghost of Tsushima** (Wohllaib, GDC 2021). No blade is stored. Every frame a compute pass walks
  the tiles near the camera, reads the painted grass type and density maps, makes each candidate
  blade from a position hash, culls it against the frustum and by distance, and appends survivors
  to an instance buffer drawn indirectly. There are two vertex counts, 15 near and 7 far, and
  density falls off smoothly per blade, not per tile.
- **Ghost of Yotei** (Sucker Punch tech deep dive, PlayStation Blog, 23 Oct 2025). The same GPU
  compute renderer, now emitting twice as much grass and as many renderable items. Compute jobs
  occlusion-cull, allocate memory and fill draw records. In a far mountain view, "over one million
  trees, rocks, and bushes are culled down to about sixty thousand individual items". Weapon swings
  write a cut buffer that the grass reads.
- **Horizon Zero Dawn** (van Muijden, GDC 2017). Placement rules are evaluated on the GPU over
  terrain maps in tiles around the camera, and the density maps are made from rules rather than
  painted. This is the part we already do on the CPU with `PlantSpecies` and `TerrainDataMap3D`.
- **Frostbite** (Wihlidal, GDC 2016) and **Assassin's Creed Unity** (Haar and Aaltonen,
  SIGGRAPH 2015) laid out GPU-driven culling and compaction into indirect draws, which every later
  grass system relies on.
- **Unreal Engine 5.7** added Nanite Foliage (instanced assemblies, voxelised far foliage). It is
  aimed at trees and shrubs. Grass in UE still comes from the Grass Type / PCG paths.

### Where our grass spends its time today

- **CPU build per tile.** At 60 blades/m2 an 8 m tile builds in about 0.25 ms. The loop is per
  blade: rule checks, height lookup, light grid, packing. At three to five times the density that
  becomes 0.75 to 1.25 ms per tile, and 12 tiles in a frame (`max_tiles_per_frame`) makes a 9 to
  15 ms spike whenever the camera crosses a tile line. This is what caps density now.
- **Raster draws whole tiles.** Godot culls each tile's MultiMesh by its AABB, so with 8 m tiles
  per-blade frustum culling would save little; most of the drawn blades are in view.
- **The path tracer's merged BLAS cap.** A tile of 3,840 blades at about 8 triangles is 31k
  triangles, under `multimesh_merged_blas_max_triangles` (65,536). Three times the density is 92k:
  the tile would fall to the expanded path, one TLAS record per blade. Denser grass needs smaller
  tiles (4 m: 23k) or fewer triangles far out.

### What fits this engine

The path tracer settles the design. `multimesh_mark_buffer_rd_changed()`
(gpu-multimesh-records.md) brings GPU-written records to the path tracer cheaply when they change
as tiles stream in. Records culled and rewritten every frame, as in Ghost of Tsushima, would mean
a merged BLAS rebuilt every frame for every near tile, and blades behind the camera would drop out
of reflections and shadows. Path tracing must not remove detail. So:

1. **Stage 3a: GPU tile fill (Horizon placement, Tsushima blades).** On the CPU, per tile, only a
   small map is baked: suitability x shade rule, light and ground height, on 0.5 m texels (256
   texels for an 8 m tile instead of 3,840 blades). It is built from the same `PlantSpecies` rules,
   so placement does not change. A compute shader then writes the tile's records straight into its
   MultiMesh (`multimesh_get_buffer_rd_rid`) from the same hashes, blue-noise rank, clumps, light
   packing and custom data as the CPU loop today, and calls `multimesh_mark_buffer_rd_changed`.
   Blades come out identical, so raster and path tracing stay matched, but the per-blade work moves
   to the GPU, where 10k blades are a few microseconds. The current CPU path stays as the
   reference and the fallback (`--test` compares both).
2. **Density and tile size.** With the CPU cost gone, raise near density (for example 60 to
   180/m2) and use 4 m tiles inside the path tracer's animated radius so every tile stays a merged
   BLAS. Thinning by rank keeps working per blade. Check the refit budget (1.5M triangles) against
   the new near count; past it, the far tiles hold their pose as now.
3. **Stage 3b (later, raster only): per-frame visible compaction.** For raster without path
   tracing, a compute pass can cull blades against the frustum and Hi-Z and apply smooth distance
   thinning and a 7-vertex far blade into an indirect MultiMesh (`use_indirect`). With path tracing
   on, the tile records stay the source. This is only worth doing if the PC timings show vertex cost
   from blades out of view or occluded.

Cloud checks: identical records CPU vs GPU (hash of the buffers), tile build time before/after,
raster vs path traced crops of the denser field at 100%, with no SHADER ERROR. GPU frame timings
need the PC.

### Built (3a)

`GrassField3D.gpu_fill` (on by default), `modules/vegetation/grass_fill.glsl`. Per tile the CPU
lists the candidate cells (blue-noise rank under the level's keep, in a fixed order), bakes the
rules and the canopy's shade rule into a 0.5 m suitability grid, and passes the 1 m light grid
and the map's height texels under the tile; one compute thread per candidate makes the blade
with the same hashes, clumps, shade avoidance and packing as the CPU loop and writes its 16
floats in place (a rejected candidate is written as a zero record), then
`multimesh_mark_buffer_rd_changed()`. The MultiMesh gets the tile's box as a custom AABB, so it
draws before the records' readback lands. A suitability corner at zero keeps the cell empty, so
blades never creep into water by interpolation.

Measured on the cloud (lavapipe, bench `docs/bench/grass --test`):

| | CPU loop | GPU fill |
| --- | --- | --- |
| Blades matching the CPU set | | 99.1% (tall grass), 100% (undercoat) |
| Main thread, whole tall field at 60/m2 | 23.4 ms | 14.1 ms |
| Undercoat field (640/m2, short radius) | 29.4 ms | 17.6 ms |
| Tall field at 180/m2 | 70.7 ms | 38.9 ms |

Raster frames of both paths in still air differ by 0.14 of 255 on average. Two fixes found on
the way, both for every grass field and MultiMesh: the blue-noise rank took a mutex per blade
(now a one-time static), and MultiMesh allocation sent a zeroed copy through the staging buffer
(now `buffer_clear` on the GPU), which together were most of the CPU path's cost too.
What stays on the CPU per tile: the candidate list, the rules grid and the MultiMesh itself.
Moving candidates to the GPU would need compaction and a count the CPU does not have; not worth
it until the PC shows the remaining cost matters. GPU time per tile needs the PC.

### Tiles filled on workers (24 Dec 2026)

What stays on the CPU per tile was still done in the frame that asked for the tile: about 2,900 near and far tiles in
100 m of the valley. A tile is now a job: the main thread copies what the scene knows (stones, wear, the undergrowth's shade), a
worker works out the candidates and the rules grid, and the main thread makes the MultiMesh and starts the GPU fill. The
old tile is drawn until its successor takes its place, four updates after its start. When the workers are behind, a tile
comes when it is ready (after 60 updates more the frame does wait): in the first version every late tile held its frame
up, 725 of 2,939 on a walk with four busy cores; now none did of 2,940.

Still filled at once: a field's first tiles, `still_shot`, the editor, `max_tiles_per_frame` 0, and tiles that a hole, a
crop field or a keep-out area cuts, whose shapes only the main thread may read. What changes only part of the ground (a burn, a
keep-out area, a hole, a mound) starts the tiles on their way there again (`_fill_outdate()`): they read the ground as it was,
and once in place they would keep those blades for good. `docs/bench/grass/tile_fill_test.gd` holds
the two ways against each other blade for blade, with a burn, a keep-out area, stones and a path that come and go while
tiles are on their way. PERF_FEATURES counts `grass_tiles`, `grass_tiles_worker` and
`grass_tiles_waited`.

### The undergrowth's shade, kept per tile (24 Dec 2026)

A tile is filled again each time the camera has come a quarter of its size nearer, with more blades on the same ground. Each
fill asked the undergrowth field (`undergrowth_field`) for its shade on up to 33 x 33 points, and each point read some twenty
fields of the ground map for the species' rules. Over a 1,200 frame walk through the valley 1,428 of 1,830 fills of far
tiles, and two of three near ones, asked about a tile that had been asked about before.

Unreal's landscape does not ask twice either: each landscape component bakes the density of its grass types once into grass
data of its own (`FLandscapeComponentGrassData`), and the instances are built from that as often as the view wants them; it
is thrown away when the ground or its layers change. Here `VegetationField3D::sward_grid()` keeps, per tile
(`VegetationSwardGround`), how well the ground suits each species that shades the sward: what the map and the rules alone
decide. What changes in play is asked again at every fill: the crowns' shade, root pits, the stand, burn and sand context, and
the species' density. What is kept says what it was made for: the map and its bake (`TerrainDataMap3D::get_bake_count()`), a
hash of the rules (`PlantSpecies::hash_site_rules()`) and the points, and is made anew when one differs. Species the ground
suits nowhere in the tile take no room. A field keeps at most 2 million values (8 MB).

The blades are the same: a walk that compared every value with a fresh one found no difference (2,223,141 points; 5,120 of 7,453 fills used what was kept).
`tile_fill_test.gd` (case 6) compares refilled tiles with a new field's after the undergrowth's patches, slopes, density or the
ground changed; a unit test (`test_sward_rules.h`) changes every property of PlantSpecies and wants the hash to follow
whatever changes the suitability. That test found that a field kept the ground heights of its first bake: blades stood at the
old heights after the ground was baked again. They are read again after each bake now.

**The shade comes from the workers too (29 Dec).** Walking the path traced slope about 11 tiles a frame begin a fill, and
the undergrowth's shade was the part of it left on the main thread: 2.1% of its samples (4 cloud cores). Now
`VegetationField3D::sward_grid_begin()` takes the nodes and the species there and `sward_grid_run()` does the points in the
tile's own task. The fill takes the tile's kept ground along and puts it back when it ends. The crowns and root pits were
behind a lock already; the undergrowth's burn, stand and sand grids have one now, held for a tile's grid. The tiles on their
way are joined before the undergrowth, its canopy or its map leaves or is baked again. `tile_fill_test.gd` (case 6) compares a
walk filled by the workers with one filled at once, and frees the undergrowth with tiles on their way. Not timed on a 4090.

PERF_FEATURES counts `grass_shade_grids`, `grass_shade_grids_kept` and `grass_shade_grids_worker` (off the main thread); and `grass_flood_maps` and `grass_flood_maps_dry` for
the flood marks ([water.md](water.md), "High-water marks").

### GPU grass per frame, checked again (6 Dec 2026)

Asked whether to switch to Ghost of Tsushima's scheme (no stored blades, regenerated every frame). Newest sources:
Ghost of Yotei (Sucker Punch tech deep dive, PlayStation Blog, Oct 2025: the same compute renderer, twice the grass,
compute jobs cull, allocate and fill draw records), UE 5.7 runtime GPU PCG grass (Epic docs, "Using PCG with GPU
processing"; a 2025 GPU PCG grass replacement reported 15 to 60 fps). SIGGRAPH 2026 Advances has no grass talk.
Not adopted: the path tracer needs stored records (regenerating them every frame rebuilds the merged BLAS, and blades
off screen would leave reflections and shadows), and the per-frame gains are already here: 3a writes blades from the
ground data on the GPU, `instance_state()` CULL drops the thinned blades, and the GPU MultiMesh cull (frustum,
occlusion, LOD bands, shadow receiver mask; gpu-driven-plants.md) works per blade every frame.

What remained was the main thread's tile build. Measured on the cloud (bench `--test`, initial build of the whole
tall field, profile by section): candidate list 153 ms, rules grid 16 ms, GPU dispatch per tile 154 ms (storage
buffer, uniform set, compute list; lavapipe, which inflates it), node and MultiMesh 6 ms.

- Built: the candidate list 2.9x faster (153 -> 53 ms; undercoat 13.3 -> 7.8 ms), the same blades (634,250 and
  219,807, the CPU comparison unchanged at 0.984 and 1.000; meadow raster frame bit-identical). A rocky tile tested
  every blade against the hashed 4 m obstacle grid; `VegetationObstaclePatch` indexes the rocks over the tile on a
  dense 1 m grid once and gives the same answers (same float steps). The blue-noise block's symmetry hash is taken
  once a 64-cell block, not per blade.
- Tried and dropped: the candidate rows and the rules grid on WorkerThreadPool with the main thread waiting
  (PlaceSetup pattern). Same blades, but slower on the cloud's 4 cores (110 vs 74 ms for the fill test): the pool is
  shared with the other fields' placement and lavapipe.
- Next, only if the PC shows tile crossings in the frame time (GRASS_REALTIME 95th percentile): one dispatch for all
  tiles built in a frame (one input buffer and compute list), the GPU cost lavapipe inflates most.

## Light inside the sward (raster against the path tracer)

Asked for: raster grass darkening inside the sward the way the path tracer shows it. Measured
first (bench `docs/bench/grass`, still air, 60/m2, mean luminance of the near, mid and far bands,
AgX): raster was not too light but too dark, front-lit 38.9 / 42.2 / 79.8 against the path
tracer's 46.0 / 49.6 / 82.9, backlit 43.4 / 44.1 / 77.3 against 49.7 / 48.4 / 77.4. Bare ground
matches to 0.5, sky to 0, so it is the blades.

What the literature does. Light in a canopy falls off as exp(-k L) with the leaf area L above
(Monsi and Saeki 1953), k about 0.5 / sin(sun) for the direct beam and 0.7..0.8 for sky light on
upright blades; the light leaves scatter slows that to exp(-k sqrt(1 - s) L), s their reflectance
plus transmittance (Goudriaan 1977), and a deep sward reflects (1 - sqrt(1 - s)) / (1 + sqrt(1 - s))
of it back up (two-stream, Sellers 1985). Games fake it: an albedo ramp to the root as the main
AO (Call of Duty BO4, Pesce), Ghost of Tsushima the same plus translucency; offline tests at
Activision found grass too dark without translucency even with GI.

What we found and changed:

- The root ramp (x0.6 at the root) sat in the albedo, so the path tracer, which shades the
  blades for real, darkened roots twice. It is now AO, exp(-0.8 sqrt(1 - s) L) with
  L = blades/m2 x mean height x width x 0.7 above the point; AO is raster-only (the path
  tracer ignores it). Path tracer near band 46.0 -> 47.7, raster 38.9 -> 41.1.
- Shadow passes widened every blade towards the light's camera (the view-space thickening reads
  CAMERA_POSITION_WORLD, which is the light there): the sward cast about twice its shadow. Now
  MAIN_CAM_INV_VIEW_MATRIX. Small in the band means (+0.5) but right.
- Tried and dropped: a custom light() (raster only too) with the transmitted sun the path
  tracer's shadow rays keep (albedo x BACKLIGHT per blade) and the Goudriaan scattered and
  upward light. Measured +1 of 255; not worth replacing Godot's light model for it.
- Where the rest of the gap is: shadowed pixels now match (10th and 25th percentile 13.3 / 24.7
  against 14.0 / 27.0); the lit blades differ (75th 60 against 70), and only in a dense sward.
  Ruled out by experiment: blade shape (single blades at 3/m2 without the undercoat land on the
  same pixels in both; two-sided quads and MultiMesh quads with rotated instances and custom
  normals shade identically, 0.651 lit and 0.369 backlit in both), the view-space widening (the
  path tracer follows view_facing), per-blade colour varyings, the trample field and the wind.
  Raster without sun shadows comes within 0.5 of the path tracer, so the open question is how
  much light reaches the blades a shadow map puts in shadow: the path tracer's light between
  blades (bounces, translucent shadow rays) against the raster's none. A measured fix needs the
  PC (denoised frames, more bounces) before guessing a fill term.

## Sky light in the gaps (raster against the path tracer, 16 Dec 2026)

Asked for: raster grass self-shadowing near the camera to match the path tracer (the reference), no visual loss, far
bands untouched (the far side is the shadow thread's). Bench meadow stills on lavapipe, 480x270, band means of the right
half in display space (AgX), + where raster is lighter than the path tracer (4 spp).

What it is not: the sun's shadow map. The sun's depth bias is 0.1% of each cascade's depth range times the blur, about
6.6 shadow texels in every cascade (10 cm in the first); with none near goes +38% to +29%, capped at one texel (as Unity
URP sizes it; Unreal's virtual shadow maps keep no constant bias at all) +32%, and with texels 5x finer as well +27%.
The normal bias changes nothing. With the sun OFF raster was still +58% near and +36% mid, far within 1-5%: the gap is
sky light, in the gaps between the near blades (near black in the path tracer, mid green in raster: the undercoat, the
blade feet and the ground under them took almost the whole sky). Tall blades alone (`--layers=0`) show the same +52%,
and no single leaf-area scale fits it (near wants 5x, mid and far 1.5x): it is the layers and the ground, not the
per-blade constant (k 0.8 checks against the leaf-angle integral: 0.68 to 0.81 for L 0.5 to 1, vertical to chi 0.5).

What changed (all raster only, as AO; the path tracer meets the blades):

- Cumulative leaf area over every layer (Monsi and Saeki 1953, summed over the species of a mixed stand): the
  undercoat's blades also sit under the main field's leaves (`overstory_lai`: its leaf area x patch cover x the share
  above the undercoat's mid-height).
- The ground under the sward: `grass_ground_ao()` in the ground shader code, exp(-sum k sqrt(1 - s) L) over the fields
  drawn there (global `grass_canopy`, from `GrassField3D._publish_canopy()`), fading out with each field's band so the
  far ground, a lit bake of the blades, keeps its colour. TerrainMaterial3D multiplies it into its sky occlusion on the
  turf; the bench ground uses it.
- The bench's raster stills run with SSAO (the game's raster tier has it; `GRASS_DIAG=nossao` without).

Results: against the path tracer, old raster -> new: sun in front near +38% -> +30%, mid +21% -> +16%, far
-1.5% -> -1.9%, far hill +3.6% -> +2.0%; sun off near +62% -> +39%, mid +39% -> +25%, far hill +6.9% -> +0.4%; sun behind
(`--sun-yaw=-30`, the sky a smaller share) near +25% -> +24%, far unchanged. With the screen-space sun shadows on as
well (PR 497): near +7%, mid +4% (sun in front), near +7%, mid +6% (behind).

Tried and left: specular occlusion from AO (Lagarde and de Rousiers 2014) moved near 4 points; the sun's bias (above);
a global leaf-area scale (darkens the far hill 12%). Still open: what the gaps keep. Godot's SSAO assumes thick
surfaces; visibility-bitmask GTAO (Therrien, Levesque and Gilet 2023, arXiv 2301.11376) treats each sample as a slab of
given thickness, which suits blades; that is the raster thread's pass.

## Gusts rolling over meadows (research)

What we have: `WeatherMap3D` already carries the turbulence the grass reads. Kaimal gust waves
(24 plane waves, frozen turbulence) and gust patches of about 6 m riding at 1.8 times the wind at
1 m (Raupach, Finnigan and Brunet 1996), the coherent sweeps behind honami (Inoue 1955). The
blades bend with the wind at their two-thirds height, instantly: a blade follows every wave at
once, quasi-statically, and the only motion of its own is a sine flutter.

What a crop does (Py, de Langre and Moulia 2006, wheat and alfalfa filmed and modelled; de Langre
2008 review): each stem is a damped oscillator, f0 about 1 to 3 Hz, damping 0.05 to 0.2. The
broadband wind drives it through the oscillator's transfer function: slow gusts are followed
with no lag, waves near f0 are amplified and lag a quarter turn, faster ones are filtered out.
Neighbouring stems near f0 lock in: the canopy waves at its own frequency, and the waves travel
downwind at the convection speed Uc of the canopy's mixing layer (about 1.8 U(h)), wavelength
Uc / f0, 1.5 to 4 m for a meadow. That travelling resonance is the honami people see.

Games: Ghost of Tsushima samples a scrolling wind field per blade and adds a per-blade
oscillation (Rockenbeck, Wohllaib 2021); UE's grass wind is a material noise. Neither has the
transfer function or the lock-in.

Plan (one stateless shader function, the same model the trees use in TreeWind3D, so a meadow and
the trees beside it answer the same gust the same way):

1. Gust waves through the blade's oscillator: each Kaimal wave keeps its phase speed but gets
   gain 1 / |1 - r^2 + 2 i zeta r| (capped at the quasi-static 1) and its lag, r = k U / omega0.
   Mean wind and patches stay quasi-static (well below f0).
2. Resonance with lock-in: the narrow-band sway Davenport's resonant part gives,
   variance S(f0) pi f0 / (4 zeta), drawn as a wave travelling downwind at Uc with wavelength
   Uc / f0 (Py 2006), per clump a small phase jitter so it is not a perfect sheet.
3. f0 per clump from blade height (taller and softer is slower, about 2 Hz at 0.4 m), zeta 0.1.
4. No change to WeatherMap3D or plant_wind(): the grass reads `weather_gusts`,
   `weather_wind_info` and the patches as they are.

Measure: wind on, raster clip over the meadow for the gallery, path traced frame, cost per frame
(the gust loop is already per vertex; the change adds a multiply per wave and two cosines).

### Built (gusts)

`grass_weather_wind()` in the blade shader, used whenever a `WeatherMap3D` publishes wind; the
fallback wind is unchanged. f0 = 2 Hz x sqrt(0.4 m / height), 1..4 Hz; zeta 0.1. Waves with
r < 0.25 pass as they are (gain within 7%), r > 4 are dropped (gain under 1/15).

Measured (bench `--raster --weather --wind=5,1`, 30 fps, 90 frames, luminance in 8 px blocks):
temporal power at 1.6 to 2.6 Hz rises 2 to 4 times (the blades' own band, travelling downwind),
below 1 Hz it falls by about 15% (the slow gusts as before, the flutter sine's 3.9 Hz peak goes).
Cost on the cloud's software rasterizer: 1.64 s -> 1.81 s per frame (+10%, vertex work on the
CPU); GPU cost needs the PC. Path traced frame clean. Clip in the gallery.

## Far grass: rings, then a voxel shell (built 18 Nov)

Paulo, 18 Nov, on the showcase sky frames: the meadow looks bald past the blades' 40 m. He picked "blade LOD
rings, then voxel shell". What the published work does:

- **Ghost of Tsushima** (Wohllaib, GDC 2021): grass to the horizon by levels of fewer, wider blades with fewer
  vertices, thinned per blade so no level boundary shows, then the terrain coloured like the grass.
- **Unreal 5.7 Nanite Foliage** and **Loubet and Neyret (2017)**, hybrid mesh-volume LoDs: far foliage as voxels,
  real geometry that keeps its mass and silhouette. Here as in the hedges' far shells and
  `VegetationField3D.far_volume`.

What we built (`GrassField3D.far_rings`, `far_ring_range` 250 m, `far_shell`, `far_shell_range` 500 m, all on):

- **Rings.** One set of blades on nested grids: a cell at level L carries one blade, picked down a chain of hashed
  children to a base cell, and the same blade carries its parent cells for as many levels up as the chain goes. That
  gives each blade a rank, and the shader keeps a blade while rank < (start / distance)^2 and widens the ones left by
  1 / sqrt of that (up to 16 times), so density falls smoothly with the square of the distance and coverage holds. No
  ring shows because nothing switches at a distance: tiles on a quadtree (16 m at level 0, twice as wide a level)
  only decide which blades exist, each holding those kept anywhere in it. Blades carry a negative width so the same
  blade shader (wind, snow, ruts, fire, colour patches) draws them. Two-segment blades in the nearest level, single
  triangles past it; shadows from the two nearest levels only. They fade in over the near tiles' outer band by the
  same rule, mirrored, so the two sets crossfade. Only the widest meadow field grows them, not crops or undercoats.
- **Shell.** Past 200 m, voxel columns on the ground: tops follow the ground (no terraces on slopes), heights from
  the rules' cover and 4 m patches, corners jittered by a hash shared with neighbours (closed and lumpy), 1.5 m
  columns to 300 m and 3 m past it. Colour is `grass_ground()` itself, the far ground's colour, so tops match the
  ground the rings stood on; sides darken into the sward. The vertex shader raises it out of the ground over the
  rings' end band and sinks it by 500 m. Its sheen is the ground's (a plain 0.5 lit its tops grey at grazing).
- Both stop at the data map's edge. Raster and path tracer draw the same geometry (vertex-shader only).

Bench: grass `--far-grass[=off|rings]` (a 640 m meadow from 1.7 m) and a `--test` check that the kept blades thin
with the square of the distance. Cost on lavapipe at 640x360, raster, against neither: rings +280k blades in 140
tiles, +69 MB memory, +976k primitives, frame 2710 to 3067 ms (+13%); the shell +67k columns in 204 tiles, +229k
primitives, +1%. First fill 120-150 ms on the main thread, then a 4 ms budget a frame. Path traced: the far meadow
keeps its texture to the horizon with no seam (bench pair). GPU cost on the PC queue.

## Colour without blotches (built 19 Nov)

Paulo (19 Nov): the meadow's colour variation read as patches, like camouflage; he wants variation without blotches
and the soft, slightly blurred look of the Nyx I grass in Star Citizen, with smooth edges between grass types and
densities. Causes found in our code:

- `grass_patch_tint` drove the hue from two octaves of square-lattice value noise at about 9 m and 2 m, at gain 1.6
  and clamped, so the hue sat at full warm or full cool over blobs a few metres across with lattice-aligned shapes.
- Rule edges (a patch's edge, a fade to other ground) thinned the blades by their rank but left them full height, so
  a sparse sward ended in a wall of tall blades; the patch noise's edge band was also narrow (0.06 of the noise).
- Every blade kept its own facing and value at any distance: past a few metres that is speckle, not softness.

What the references do:

- Ghost of Tsushima (Wohllaib, GDC 2021): Voronoi clumps share height and facing; colour along each blade from a
  texture; artist-authored far tiles; and with distance the blades' normals blend towards a clump-based common
  normal, which takes the glints and flicker out of distant grass.
- Star Citizen Planet Tech v5 (CitizenCon 2954, starcitizen.tools/Planet_Tech_v5): "continuous variation to biomes",
  "unrepetitively tiled blending"; meadows lit "more like a mass of fine fibers than a flat surface"; ground layers
  with transitions that blend; density from competition, woodland thinning gradually into grassland.
- Horizon Zero Dawn (van Muijden, GDC 2017): density maps placed by dithering against a per-instance threshold, so
  density ramps are soft and species interpenetrate at ecotones (we already do this with the blue-noise rank).

Built:

- Colour: hue from two rotated, domain-warped octaves at about 70 m and 25 m with a soft (x / (1 + |x|)) response and
  0.55 strength, plus per-blade hue and value. No mid-scale hue blobs, no lattice shapes; the ground under the blades
  takes the same field (grass_ground()).
- Soft edges: blades left where the rules thin the sward grow shorter, half height at the edge (`_edge_height`, the
  GPU fill the same, in sixteenths so both fills agree); the patch noise's edge band is twice as wide (0.12). A patch
  now tapers over metres in both density and height.
- Softness with distance: from 6 to 35 m from the fade band's centre the blade normal eases 55% towards the ground's
  up and the tint 50% towards the large-scale drift (Ghost of Tsushima's common normal). Done in vertex() from the
  fade band, so the shadow pass and the path tracer see the same.
- Cost: a few ALU per vertex; no new data.

## The ground's tint, once a pixel (28 Dec)

`grass_ground()` is laid over the stored ground for every pixel of a terrain with `grass_tint_enabled`. Its turf is noise:
36 lattice noises of four hashes each for a pixel under grass, 29 now and 9 far off. What changed, in the order a pixel meets it:

- `grass_ground_state()` reads the cover, its patches, the band and the tread once. The colour, the sheen
  (`grass_ground_specular_at()`) and the shade (`grass_ground_ao_at()`) take it, where each read the maps again.
- No turf is worked out where none shows: on bare ground, and between the patches of a thin sward.
- The matted streaks and the thatch turn along the same directions, worked out once (`grass_streaks2()`).
- Streaks finer than a pixel fade to their mean between one and two noise cells a pixel (frequency clamping, Norton, Rockwood
  and Skolmoli 1982; the rock detail does the same). At 1080p and a 60 degree view the finest go from 14 m and all of them
  from 60 m, 20 of the noises with them. The thatch is a threshold on the streaks, so its edges widen by what they lose
  and it keeps its share of the ground.

The first three leave every pixel as it was. The fade changes only pixels past 14 m, which aliased: 0.2/255 on average
in the grass bench's dry meadow. `grass_ground(world_pos, albedo)` keeps every detail for shaders that do not know their
pixel's width; `grass_ground_at()` takes it.

## Which way blades face (built 23 Dec)

A terrain picture showed hard-edged light and dark patches with straight sides in short turf, in raster and path
tracing alike. The blades of a clump shared one direction (within 46 degrees, after Ghost of Tsushima) and leaned that
way, so each 1.2 m Voronoi cell caught the sun as one tilted sheet and met the next along a straight line.

What real swards do:

- Sonohat et al. 2002 (Plant, Cell & Environment 25, 529) digitised tall fescue with white clover in 3D: the fescue's
  leaves stand at 66 degrees on average, and although it was sown in rows its leaves lay at random between the clover's.
- Combes et al. 2011 (Annals of Botany 108, 1203) digitised four clover swards: leaflet azimuths are uniform over the
  whole sward, in every layer and in every slice of it.
- Evers 2006 (Wageningen thesis, spring wheat, 281 shoots): most successive leaves on a shoot stand near 180 degrees
  apart, so even one tiller has no common side.

We found no measured azimuths for a pure grass sward, so an even spread is read from the three together.

So a blade's yaw is its own hash, even all round (`blade_yaw()`), and a clump keeps what neighbours do share: height,
how far they lean and dryness. The clump is looked up from a spot up to 0.35 clump sizes away (`blade_clump()`), so
neighbouring tussocks grow into each other over about two thirds of a clump instead of meeting along an edge. The same
in the processor's fill, the GPU's fill and the far colour's bake. Wind, mowing, lodging and trampling still give the
sward a direction where something laid it over.

## Grass on burnt ground (built 19 Nov)

Grassland is the quickest cover back after a fire: perennial grasses resprout from the crowns within weeks
and close the sward within the first growing season, short and sparse at first (fire ecology reviews of
temperate and Mediterranean grassland; the same 0.7 year recovery PlantGenerator.get_burn_recovery gives the
grass presets). The engine side follows VegetationField3D: the fire contract's WorldFire.burn_age_at, sampled
once a bake on a grid over the map (cell at least 2 m), bilinear between cells with unburnt cells counted as
recovered, so the scar's edge grows in over a cell rather than on a hard line.

- GrassField3D.burn_recovery (default 0.7 yr; the rules' PlantSpecies.burn_recovery wins when set; 0 off).
- The cover multiplies the rules' suitability on every path: CPU blades, the GPU fill's 0.5 m grid, the far
  shell, the ground tint. The blade height follows the same suitability (_edge_height), so regrowth is short
  first. get_burn_cover_at(position) for scripts.
- Bench: grass --test checks a fortnight-old scar (no blades) and a four-month one (0.51 of the blades,
  0.87 of the height) on the GPU and CPU fill; `--burn=A` frames a scar A years old.
- Live fires: the fire contract carries a change log (WorldFire.burn_changed(area), get_burn_generation(),
  burn_changes_since()). WorldBurnScar3D reports on enter/exit, move and edits; a fire in play reports the
  cells it burns. GrassField3D checks the generation at most twice a second, samples its grid again over
  the changed area only, and marks the near tiles, rings, shell tiles and ground tint over it stale; each is
  replaced once its successor is built, so nothing flashes. Bench: grass --test burns ground after the
  grass is built, with no rebuild: 0 blades, then 17 of 35 at four months, then all back once it goes.
- Not yet: VegetationField3D still reads ages once a setup; the fresh-flush colour of regrowth (brighter
  green) would need a channel to the blades.

## Sand seas and radius 0 (19 Nov)

- The sward keeps off desert sand seas like VegetationField3D's non-sand species: the generator's sand-sea depth
  sampled once a bake (cell at least 2 m, up to 1024 a side), bilinear, cover 1 - smoothstep(0.05, 0.3, depth),
  unless the rules are a sand plant's (dune, coast or sand mobility rule). Vegetation bench `--desert` checks it.
- radius 0 now draws nothing. Before, radius was clamped to 1 m and the far rings and shell still covered
  the view out to 250 and 500 m.

## Regrowth flush on burns (19 Nov)

Burnt grassland reads greener than the sward around it through its first season: the fire took the standing dead
(thatch and dry tips) and the regrowth is young leaf, richer in nitrogen on the ash (the post-fire "green flush"
seen in NDVI after grassland fires). GrassField3D bakes a flush map from its burn grid (1 on a fresh burn,
smoothstep to 0 by 1.5 years): blades there lose their dry tips and thatch and tint (1.10, 1.22, 0.84).
VegetationField3D passes the same flush to the plant shader in INSTANCE_CUSTOM.w's fraction (the species index
keeps the whole part), tinting living tissue the same way. Bench grass `--burn=A --wind=0,0`,
GRASS_NO_FLUSH=ab saves the frame without it too.

Burn plant LODs: fire moss capsules and the ash on charred stems and burnt tussock are many tiny islands that
meshoptimizer cannot thin; they now take the leaf cards' rank-ordered chain (Cook et al. 2007, stochastic
simplification with area kept): fire moss capsules 3.8k to 154 triangles at the far LOD. In the burn bench view
only 2% fewer primitives (3.10 M to 3.04 M): the heath around, not the burn set, holds most of them.

## Prefiltered far blades (19 Nov)

Past a few metres a blade is a pixel or two wide, and its own base-to-tip ramp and its dry or dead odd one out
alias into grit (non-linear pre-filtering, Bruneton and Neyret 2012: shade with the footprint's mean, not a
point sample). The meadow fragment now eases each blade's colour towards the sward's mean (base to tip at 0.6,
dry tips and thatch by their shares) by half over 6 to 35 m (the same distance softening as the normals and
tint), and raises its roughness to at least 0.8 there, so the far meadow reads soft. Measured on the far view
crop: pixel-to-pixel contrast down about 5%. Much of the rest of the softness in the reference (a far meadow
as a soft mass) comes from temporal AA and upscaling in game, which the cloud bench does not run.

## Fibre shading (Paulo's pick 19 Nov)

Paulo: the Star Citizen Nyx meadows read "more like a mass of fine fibers than a flat surface" (Planet Tech v5); he
wants that look, shown before/after before it is pushed.

What it is: light on a sward of thin blades behaves like light on fibres. Every blade is long and narrow, its surface
curves across its width (keeled, folded or rolled leaves), so its normals spread across the blade and barely along it.
The specular highlight is then stretched across the strands into a band that runs over the whole meadow and moves
with the wind combing it, as on hair (Kajiya and Kay 1989) or brushed metal; a flat GGX lobe gives point glints
instead. Sources:
- Kajiya and Kay 1989, fibre specular from the strand tangent; Scheuermann 2004 (hair in real time, shifted lobes).
- Burley 2012 (Disney BRDF) anisotropic GGX with alpha_x, alpha_y; Heitz 2014 anisotropic Smith masking; Heitz 2018
  visible-normal sampling, which already takes two alphas.
- Pesce, "Making a greener grass" part 2 (Call of Duty BO4, 2024): close up "grass seems to be made by strands that
  create a strong anisotropic effect"; a V-shaped normal across the blade from its mid vein thins the highlights;
  specular driven by gloss, Fresnel kept down; normals return to the terrain's far away.
- Patry 2020 (Ghost of Tsushima, SIGGRAPH shading course): anisotropic asperity scattering for fine fibres (the
  grazing fuzz); a later step if the sheen is missing.

State in the fork: raster has Godot's ANISOTROPY (anisotropic GGX, aspect sqrt(1 - 0.9 a), alpha_x = alpha / aspect
along the tangent); the path tracer reads ANISOTROPY and drops it, so any material using it already loses its
highlight shape under path tracing. The path tracer has a fibre BSDF (HAIR, Chiang et al. 2016) for round strands, but
blades are flat leaves, not cylinders, and raster has no match for it.

Plan:
1. Path tracer: anisotropic GGX in its specular lobe (eval, VNDF sampling and pdf) from the material's ANISOTROPY and
   ANISOTROPY_FLOW with raster's mapping and tangent frame, so raster and path tracing agree for every material
   (brushed metal, hair cards, grass). Costs nothing for materials without it.
2. Grass shader: tangent across the blade, binormal along it; ANISOTROPY about 0.8 so the lobe spreads across the
   strands; the across-blade normal folded at the mid vein (Pesce) instead of rounded, so each blade carries a thin
   bright line; softened with distance (v_soft) into the far sward's look.
3. Checks: same-run before/after raster frames and a path-traced crop; mean colour and highlight size measured.
   Cost: a few ALU a pixel in raster; the path tracer only on anisotropic hits.

Findings (19 Nov):
- A smoother, shinier blade (roughness x0.5, F0 0.04) with the anisotropy brightened the path-traced sward by about a
  quarter and the raster one by about 1%; dropped. The blade keeps its roughness and F0 and only the lobe's shape
  changes (ANISOTROPY = fibre_shading, 0.8), which keeps raster and path tracing together.
- Spheres under a procedural sky, raster against path tracing, roughness 0.35 and 0.8: the anisotropic lobe keeps its
  energy within 1% under path tracing (it loses a little at roughness 0.8, where the wide axis passes alpha 1 and
  single scattering loses light, as the isotropic lobe does).
- Path tracer bug found on the grass: two-sided blades are often seen from behind their bent normal. The isotropic
  path clamps NdotV and weighs masking with that clamp; the anisotropic one weighed masking at V's real depth over the
  clamped 1 / NdotV, which blew single samples up into bright speckles. Now V and L enter the masking clamped as the
  isotropic path takes them, and visible-normal sampling sees a V just above the surface.
- Which way: stretched across the blade (TANGENT) the lobe only dulled the sward at 1280 close up (near-sward mean
  36.6 to 36.5, the sunlit patches' sheen gone); stretched along it (ANISOTROPY_FLOW onto BINORMAL) lit blades carry
  the highlight as streaks down their length (mean 40.4), the fibre look. Shipped along the blade, with the fold at the
  mid vein (NORMAL_MAP, flat tilted halves; fades with fwidth(UV.x) and v_soft, so only close blades show it).

Footprint in the path tracer (16 Dec): raster fades the fibre sheen, the mid-vein fold and the veins as a blade drops
under a few pixels wide (fwidth(UV.x)); hit shaders have no screen derivatives (fwidth is about zero there), so the path
tracer kept the full sheen at every distance and far grass came out brighter than raster (shadow thread: far +12%, far
hill +23% with the shading-normal adaptation on). The blade's half width as drawn (its face plus the view-facing
widening, times its scale) is now packed into the salt varying (the shader was at the 32-varying limit; 31 on Apple's GPUs and 28 on Adreno's, so its floats share six vec4s since), and a path-traced
hit takes fw = RAY_PATH_FOOTPRINT / blade width: the ray cone's width on the blade (Akenine-Moller et al. 2021),
widened after a diffuse bounce, the same measure the terrain's bounce level of detail uses. Grass bench 480x270, sun in
front, PT 4 spp against raster: with the adaptation on far hill +6.7% to -1.7%, far -0.1% to -3.3%; mid and near drop
8 and 6 points, since raster's own sheen is fully faded in every band at this size (raster with fibre_shading 0 is the
same frame within 0.1%). Sun off: unchanged. The cone's width is taken on the surface (over cos to the geometric
normal), so at grazing views it fades a little earlier than raster.

## References

- Wohllaib, Procedural Grass in Ghost of Tsushima, GDC 2021.
- Rockenbeck, Blowing from the West: Simulating Wind in Ghost of Tsushima, GDC 2021.
- Jahrmann, Wimmer, Responsive Real-Time Grass Rendering for General 3D Scenes, I3D 2017.
- van Muijden, GPU-Based Procedural Placement in Horizon Zero Dawn, GDC 2017.
- Carrier, Procedural World Generation of Far Cry 5, GDC 2018.
- Sousa, Vegetation Procedural Animation and Shading in Crysis, GPU Gems 3, ch. 16 (2007).
- SimpleGrassTextured, https://github.com/IcterusGames/SimpleGrassTextured (MIT), code read.
- GodotGrass, https://github.com/2Retr0/GodotGrass (MIT), code read.
- Sucker Punch, Ghost of Yotei tech deep dive, PlayStation Blog, 23 Oct 2025.
- Wihlidal, Optimizing the Graphics Pipeline with Compute, GDC 2016.
- Haar, Aaltonen, GPU-Driven Rendering Pipelines, SIGGRAPH 2015 Advances course.
- Py, de Langre, Moulia, A frequency lock-in mechanism in the interaction between wind and crop canopies, J. Fluid Mech. 568, 2006.
- de Langre, Effects of wind on plants, Annu. Rev. Fluid Mech. 40, 2008.
- Inoue, Studies of the phenomena of waving plants ("honami") caused by wind, J. Agric. Meteorol. 11, 1955.
- Monsi, Saeki, On the factor light in plant communities and its importance for matter production, 1953 (Annals of Botany 2005 translation).
- Goudriaan, Crop micrometeorology: a simulation study, Pudoc 1977.
- Sellers, Canopy reflectance, photosynthesis and transpiration, Int. J. Remote Sensing 6, 1985.
- Pesce, Making a greener grass, part 2 (Call of Duty: Black Ops 4 vegetation), c0de517e.com, 2024.

## Contact from the real collision shapes (26 Nov, Paulo: "Real PhysX contacts")

The trample field (stage 2.2) pressed one disc per body: the radius of its first collision shape, round its
origin. A car pressed a disc the size of its chassis box, a ragdoll one disc, and a wheel never pressed where its
tyre met the ground.

- **What games and papers do.** Crysis 3 (Sousa, GDC 2013, "Rendering Technologies of Crysis 3", slides 29-40)
  samples physics each frame for colliders near the grass, converts their collision geometry into "a small sphere
  set" and collides the blades against it. Jahrmann and Wimmer (I3D 2017) also represent colliders "as
  collections of spheres" and keep a collision strength per blade for "a persistent crippling effect". NVIDIA Turf
  Effects (2015) takes height fields and dynamic primitives, with recovery speed set by the developer. Ghost of
  Tsushima's GDC 2021 talk, as far as the public summaries go, covers art direction and wind, not contact.
- **What we do.** Every body in `grass_trample` or `world_contact` is read as a sphere set from its real collision
  shapes at their real transforms (`WorldContracts::contact_spheres`): a sphere as itself, a capsule or cylinder as
  a chain along its axis, a lying cylinder (a wheel) as a ring of tread-wide spheres round its rim, a box as a grid,
  any other shape as its bounding box. Ragdoll bones (PhysicalBone3D while simulating) and VehicleWheel3D tyres
  (radius, meta `deform_wheel_width`) join their body's set, and the contact points the physics server reports for
  the body (a RigidBody3D with contact monitoring) add a small sphere each. Each sphere carries its own velocity,
  the body's linear velocity plus its spin about the body's origin, so a spinning wheel throws the blades back.
- **Pressing.** A sphere bends only the blades it reaches: its widest slice within the sward's height is the
  footprint, and the strength is how far below the blade tops it reaches (1 at the ground, 0 at the tips). A
  chassis riding over the grass touches nothing; its wheels and anything dragging press their own prints.
- The same sphere sets drive the leaf litter a body kicks up (LeafFall3D) and the stems it shakes pollen from
  (VegetationPollen3D); meadow plants bend through the grass's own map. Branches (TreeWind3D) are the trees owner's.
- Next, if wanted: Jahrmann's persistent collision strength (heavy or long contact recovers more slowly).

## Arching leaves (30 Nov, bamboo meadow reference: "Grass is longer and curves more")

A tall rank sward's leaves do not stand as rods: each lamina is a cantilever loaded by its own weight, and its tip
deflection grows with the cube to fourth power of its length (Niklas 1992, *Plant Biomechanics*, ch. 4), so past about
30 cm the leaf turns over and its tip hangs below its base's level. Cogon grass (*Imperata cylindrica*) has leaves of
3 to 100 cm by 2 to 20 mm on culms to 1.2 m (Kew GrassBase); Miscanthus is similar and longer.

Game grass keeps two numbers a blade: its tilt (where the tip points) and its bend (how curved it is), the Bezier's
middle control point set from both (Wohllaib, "Procedural Grass in Ghost of Tsushima", GDC 2021; the AMD GPUOpen
mesh-shader grass sample moves the tip and restores the length). Our blade had tilt only, its middle point barely off
the chord, so long blades read as straight sticks.

`GrassField3D.blade_arch` (0 to 1, default 0: every existing sward unchanged): the blade follows a circular arc of its
own length, from a stiff base at a third of its lean to a tip turned past the lean by the arch (up to 2.5 rad from
upright, so the tip hangs), the arch growing with the blade's height (smoothstep 0.15 to 0.8 m) and varying per blade.
The wind still sets the lean, so gusts lay the arc over; an arched leaf turns its face up (its width across its
bending plane). Arc in closed form: x = h (cos b0 - cos b) / db, y = h (sin b - sin b0) / db.
The bamboo test shot uses it at 0.75 with blades 0.45 to 1.05 m, 11 mm wide, six segments.

## Rest variants (path tracer, 15 Dec)

Grass used to be "never rest" for the path tracer: every blade's shape is built in vertex(), so each tile needed a
capture of its own, and the meadow held about 970 MB of the 1 GB capture budget. Past the animated radius the blades
now stand still and trace as instances of a few shared blades (one BLAS each, instanced per blade), the way shipped
titles trace far foliage (shared BLAS plus instances, Indiana Jones and the Great Circle; rigid past a cutoff,
NVIDIA HPG 2026).

A blade at rest is fixed by its record: height h (custom x times season_height), width w, the lean, the arch draw,
and the bitten share of a grazed blade. Its shape is linear in h and w, so a canonical blade at height and width 1
maps onto any blade by one affine transform in the blade's frame: x = width along its face (square to the lean for
an arched or face-up blade, else the blade's own x), y = h up, z = h along the lean's way, then the lifts (rut depth,
hay windrow, terracette step). Only the lean's angle, the arch and the bite change the shape, and those are binned:
- the lean, 16 bins over 0 to 1.45 rad (off by at most 0.05 rad);
- the bitten share, on the taper's square in thirds (an unbitten blade exact);
- with blade_arch, the plain Bezier (a lying cut blade) plus 9 steps of the arch's share.
That gives 64 variants for a plain sward and 640 for an arched one, each a few dozen triangles.

Interface (render mode `rt_vertex_rest_variants` on the meadow material, the path tracer's side in the meadow work):
- `IN_RT_REST` (bool, false everywhere but the path tracer's rest passes). With INSTANCE_CUSTOM.x < 0, vertex() draws
  the canonical variant that `GrassField3D.get_rest_variant_custom()` names (captured once, at identity). On a real
  record, vertex() draws that blade's own rest pose: every effect the world's maps hold (snow press, ruts, dormancy,
  storm lodging, deer beds, flood combing, fire, hay, snowmelt mats, grazing, fairy rings, terracettes, climate, burn
  regrowth), without wind or trampling. Flattening is in the rest pose by construction, with no map list for the
  engine to keep in step.
- View facing stays (15 Dec): without it the far sward lost its cover. Blades seen edge-on are lines, the darker
  ground shows, and the far hillside came out 8 to 17% darker in raster and 6 to 27% in the path tracer (PR 536
  check, lavapipe). At rest the widening is taken from the blade's base, so it is one shear along the record's x
  axis. The records depend on the main camera, so the record pass refreshes them as it moves; far away the angle
  changes slowly.
- vertex() writes `RT_REST_VARIANT` (int, negative: no record, the blade is gone) and `RT_REST_TRANSFORM` (mat4, the
  record's own frame), so the traced copy is tile transform x record x RT_REST_TRANSFORM over that variant's BLAS. In
  other passes both are throwaway locals.
- Check: grass bench `GRASS_REST=ab --wind=0,0 --out=X.png` saves X_rest.png (rest pose) and X_restvar.png (each
  blade as its variant through its transform); the pair shows the binning's error.

### A hit reads what its blade kept

(24 Dec 2026)

A path traced hit runs vertex() for the varyings. For the blade that was the largest hit shader of the meadow and the
valley: of its 38,353 instructions 15,859 read the grazing, flood, snow, fire, hay, burn, salt, tint and ground maps
again, for values that are the same all over the blade.

What others do: Unreal evaluates a material's vertex interpolators at the hit and asks for as little as possible there;
NVIDIA's path tracing work on Indiana Jones (2025) and Capcom's on RE Engine (GDC 2026) both name the live state and
size of the hit shaders as the cost to cut, by moving work out of them. A blade already has a pass that runs vertex()
once a copy, the capture or the rest record, so that is where its values are worked out.

- `RT_KEEP_0` to `RT_KEEP_2` (uvec4, vertex() outs of any spatial shader). In a capture or a rest record pass vertex()
  writes them; vertex 0's values are kept once a copy, 48 bytes, instead of the capture's copy of vertex()'s inputs, or
  after a rested tile's records. At a hit (`IN_RAY_TRACING`) they hold what was kept. In other passes they are
  throwaway locals. Such a shader has no vertex() inputs at a hit: `VERTEX` is the hit itself, on the shaped blade.
  With `rt_vertex_far_rest` they are kept with a tetrahedral cage's corners alone, for hits on the caged copies and on their
  mesh parts ([plant-generator.md](plant-generator.md), "The twist's wind is kept with the plant's pose"); a captured copy's
  hits read zeros.
- `grass_keep()` packs the blade's pose, bites, snow, melt, salt, regrowth, tint and ground normal; `grass_kept()`
  unpacks them. The place along the blade is its UV. What changes along the blade (snow height, width, normal) is still
  worked out at the hit, and so are wetness, frost and wet contact, which weather changes on a blade that rests.
- A resting tile's records are rewritten when vertex() may answer differently (a map, the camera). When the blades did
  not move, their joined patch BLAS stays and only the kept values are replaced: the change test leaves them out.

Hit shader (RADV, offline, instructions / registers / spilled / memory reads):

| | Before | After |
|---|---|---|
| Camera hit | 38,353 / 221 / 3,047 / 6,729 | 24,076 / 201 / 1,729 / 3,868 |
| Bounce hit | 32,179 / 191 / 2,065 / 4,786 | 18,650 / 169 / 583 / 1,637 |

Check: `docs/bench/persistent_mm --scene=rest|walk|cut|views --keep=off|on`: the blades' colour comes from a map that is
rewritten in place, kept with the blade or read at each hit; no pixel may differ (Precheck runs the first).
