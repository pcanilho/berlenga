# Ground deformation: footprints and ruts in sand, soil, mud and leaf litter

Research note, 10 Nov 2026. Written before the code. Goal: the deform field that already gives
snow its trails (docs/ideas/snow.md, stage 2) also marks bare ground: boots, hooves, wheels and
dropped bodies leave prints in sand, soil, mud and forest litter, walls slump to the material's
angle of repose, the ground's own moisture decides how a print looks and lasts, and both
renderers draw the same geometry.

## What we already have

- `SnowSurface3D`: a camera-following field of dent and rim heights (32 m at 6.25 cm), mass
  conserving, pressed by bodies in `deform_groups` with Bekker sinkage, tiles cached when the
  camera leaves, a heightfield collision patch, refilled by snowfall and wind. Its geometry is a
  vertex-displaced grid traced from its capture under path tracing.
- `SnowCover3D`'s ground query: `TerrainDeformer3D`, `TerrainDataMap3D`, anything with
  `get_height`, Terrain3D by name, or a raycast. Any ground node needs exactly this.
- `WeatherMap3D` wetness (0 to 1, from rain and drying) and canopy closure: the moisture that
  turns soil to mud and the crowns that drop litter.
- `TerrainGenerator3D.get_geology_at()`: soil depth and bare rock (rock does not print).
- `TerrainDeformer3D`: authoring-time brushes on a coarse heightmap. Not for footprints.

## How others do it

- **Sumner, O'Brien and Hodgins 1999, "Animating Sand, Mud, and Snow"** (Computer Graphics Forum
  18(1)). A height field of columns. A rigid body pressing in moves the material under it either
  into compression or sideways to the edge of the contact, outward from the body, so a lip forms
  around it. Then an erosion pass: wherever the slope between neighbouring columns exceeds the
  material's angle of repose, a share of the difference moves downhill, repeated until stable.
  The three materials differ only in four numbers: the compression ratio, the angle of repose,
  the erosion share per step, and how far from the contact the lip is spread. This is the method
  we build; our snow field already does the first half, mass conserving.
- **Onoue and Nishita 2003, "Virtual Sandbox"** (Pacific Graphics), and **2005, "An Interactive
  Deformation System for Granular Material"** (Computer Graphics Forum 24(1)): the same height
  field with the repose test run only where something changed, plus material lying on top of
  objects. The "only where it changed" part is what keeps it cheap; we keep a per-tile settle flag.
- **Zhu and Bridson 2005, "Animating Sand as a Fluid"** (SIGGRAPH), and the material point method
  (Stomakhin et al. 2013, "A Material Point Method for Snow Simulation"; Klar et al. 2016,
  "Drucker-Prager Elastoplasticity for Sand Animation"): full 3D granular flow. Correct for
  avalanches and spilling buckets; far too costly for a ground that is mostly still and a few
  centimetres deep. Not used.
- **Shipped games.** Batman: Arkham Origins (Barre-Brisebois, "Deformable Snow Rendering in Batman:
  Arkham Origins", GDC 2014), Rise of the Tomb Raider (Michels and Sikachev, "Deferred Snow
  Deformation in Rise of the Tomb Raider", GPU Pro 7) and God of War Ragnarok (GDC 2023) all
  render a camera-centred deformation texture into a tessellated or displaced ground; the same
  texture drives mud in their later work. None conserves mass or slumps walls: a print is a
  stamped shape. Unreal Engine's Virtual Heightfield Mesh with a runtime virtual texture is the
  engine-side version of the same idea. Journey's sand (Edwards, "Sand Rendering in Journey", GDC
  2013) is the reference for how disturbed sand reads: darker, with sharper glints on the walls.
- **Soil mechanics, for the numbers.** Bekker's pressure-sinkage relation (Bekker 1969,
  "Introduction to Terrain-Vehicle Systems") with the soil values tabulated in Wong, "Theory of
  Ground Vehicles" (dry sand: n 1.1, kc 0.99, kphi 1528; sandy loam at 15% moisture: n 0.7, kc
  5.27, kphi 1515), the same table our snow values come from. Angle of repose of dry sand 30 to
  35 degrees (Al-Hashemi and Al-Amoudi 2018, "A review on the angle of repose of granular
  materials", Powder Technology 330). Damp sand stands much steeper because water bridges hold the
  grains (Hornbaker et al. 1997, "What keeps sandcastles standing?", Nature 387), which is why a
  print in a wet beach keeps sharp walls and one in dry dune sand caves in to a dish. Mud is a
  yield-stress fluid (Coussot 1997, "Mudflow Rheology and Dynamics"): it keeps a print's shape
  when still and creeps back slowly, and it is nearly incompressible, so what a boot pushes down
  squeezes up as a lip. Wet surfaces darken (Lekner and Dorf 1988, "Why some things are darker
  when wet", Applied Optics 27), so freshly turned ground, which is moister than the dried crust,
  reads darker until it dries.

## What we build

### It outgrows the snow module

Sand, soil and mud are not snow, and the shared parts are not snow-specific. So:

- **A new module, `modules/ground`.** It holds the deform field as an internal C++ class
  (`GroundDeformField`: dent and rim arrays, the camera-following shift, the tile cache, pressing
  with mass conservation, the mover scan, Sumner's slumping), the ground query moved out of
  `SnowCover3D` (`GroundHeightQuery`), and the new node `GroundSurface3D`.
- **`SnowSurface3D` moves onto the shared field** in the same change, losing about 500 lines of
  its own copy; its behaviour and its checks stay the same. The snow module then depends on the
  ground module (it already depends on `terrain_deform` and `weather`).
- `TerrainDeformer3D` stays as it is (authoring brushes on the terrain thread's module).

### GroundSurface3D

One node per scene, following the camera like the snow surface, over a field 32 m wide at
6.25 cm by default.

- **Materials, per field texel, from rules.** `ground_type` picks the base (sand or soil). The
  moisture comes from `WeatherMap3D.get_wetness_at()` (or a fixed `moisture` when there is no
  weather map) and blends each parameter from its dry to its wet value, so soil turns to mud and
  dry sand to damp sand as it rains, with no separate mud type. Under tree crowns
  (`get_canopy_closure_at()`) a litter layer lies on top, `litter_depth` times the closure.
  Where `TerrainGenerator3D` says bare rock, nothing prints. A `type_map` image can override the
  base per place (a sandy path through a field).
- **Per-material parameters** (dry to wet):

  | | sand | soil to mud | leaf litter (layer) |
  |---|---|---|---|
  | Bekker n, kc, kphi | 1.1, 0.99, 1528 (Wong, dry sand) to firmer damp sand | 0.7, 5.27, 1515 (Wong, sandy loam 15%) to soft mud, fitted to 5 to 10 cm under a boot | compresses to a third of its depth under a boot |
  | Rim share (pushed out, the rest compacts) | 0.8 to 0.7 | 0.4 to 0.95 | 0.1 |
  | Angle of repose | 33 to 70 degrees | 40 to 25 degrees | 60 degrees |
  | Slumping | fast (walls collapse within a second when dry) | slow creep when wet (minutes) | none |
  | Loose depth (deepest print) | 0.3 m | 0.08 to 0.3 m | the layer, then the soil under it |
  | Turned ground | darker (damp grains from below), drying over minutes | darker and glossier when wet | soil shows through |

- **Pressing.** The same contact and Bekker sinkage as the snow field, with the column's own
  parameters. Bodies are found the same way (`deform_groups`, shapes, rigid body mass, character
  mass and boot area). The meta keys `ground_mass` and `ground_contact_area` override, and the
  snow ones still work.
- **Slumping (Sumner 1999).** After a press, every changed tile is marked settling. For each
  settling texel and its eight neighbours, the step in the surface (ground plus rim minus dent)
  is compared with the step the undisturbed ground already had there: only what deformation added
  beyond the angle of repose moves downhill, a share per step set by the material, until nothing
  moves and the tile sleeps. Undisturbed slopes are never touched, so a hillside steeper than
  sand's repose does not start to slide.
- **Ageing.** Wind slowly fills dry sand prints (the weather map's wind speed over the threshold
  for sand transport, about 5 m/s at 10 m), rain softens soil prints, and wet mud creeps back.
  "Rain filling prints" with water and debris kicked up were not picked.
- **Snow on top.** Where a `SnowCover3D` has more than a few centimetres, the snow surface takes
  the print and the ground does not.

### Drawing it: the ground's own material, lowered terrain, a displaced patch

Prints go below the terrain, so the terrain must get out of the way where the patch is, in both
renderers. Discarding terrain fragments would need an any-hit test in the path tracer for every
terrain triangle; moving the terrain's vertices does not, because displaced vertices are traced
from their capture (docs/ideas/displaced-hit-varyings.md). So:

- **A `BaseMaterial3D` feature, `ground_deform_enabled`**, which a ground material turns on. On
  the terrain it lowers the vertices inside the field by `skirt` (0.5 m), faded to nothing over
  the field's outer edge, so the terrain hides under the patch with no gap. On the patch (a copy
  of the same material the node makes, with `ground_deform_patch` set) it lifts the vertices to
  the ground plus rim minus dent and sets the normal and tangents from the same height function.
  Turned-ground darkening and roughness come from the same field texture. The ground lattice, the
  field and their rects are global shader uniforms (`ground_deform_map`, `ground_deform_rect`,
  `ground_deform_height`, `ground_deform_height_rect`, `ground_deform_skirt`).
- **The same lines as shader code**, `BaseMaterial3D.get_ground_deform_shader_code()`, for
  `ShaderMaterial`s and Terrain3D's shader override (one source, generated by the same C++).
- **Under path tracing**, the geometry needs nothing: both the lowered terrain and the patch are
  captured. The turned-ground tint on a `BaseMaterial3D` patch is applied in the ray generation
  shader like wetness and snow: a material flag (subsurface bit 29) and the field texture and rect
  in `rt_params` 60 to 63 (`RT_PARAM_COUNT` 60 to 64). Shader materials run their own code there.
- **The patch** is a tensor grid over the field: 6.25 cm over the middle 16 m, 12.5 cm out to the
  edge, so prints are geometry, not normal-map detail, and the path tracer sees all of it. UVs are
  world XZ in metres (the generator's terrain has no UVs; its materials map by world position).
- **Collision.** The terrain's collider stays where it was: bodies stand on the undisturbed ground
  and the print forms under them by Bekker sinkage (2 cm in dry sand, up to 10 cm in mud).
  `get_surface_height_at()` gives foot placement the true surface. Unlike snow, which lies above
  the terrain, a heightfield patch here would sit under the terrain's own collider and do nothing.

### Crusts (after the ground)

Snow that thawed and refroze carries a crust (SNOWPACK, Lehning et al. 2002, "A physical SNOWPACK
model for the Swiss avalanche warning"; Crocus, Vionnet et al. 2012, "The detailed snowpack scheme
Crocus and its implementation in SURFEX v7.2"). SnowCover3D tracks a crust strength from melt and
refreeze; a boot below the crust's bearing pressure stays on top, one above it breaks through,
leaving plates at the print's edge. Separate change, after this one.

## Cost and checks

- **CPU.** Pressing as the snow field. Slumping only on settling tiles: a 4 m tile is 4,096 texels
  times eight neighbours per pass, a few passes per frame while it settles, then it sleeps.
  `get_step_time_msec()` reports it; the bench prints it.
- **GPU.** The patch grid is about 115,000 vertices, captured each frame under path tracing like
  the snow surface; the terrain's material gains a texture read per vertex. Timings go on the PC
  queue.
- **Checks (bench `docs/bench/ground`, `--test`).** Volume is conserved through press and slump;
  a print in dry sand slumps to a dish whose walls are no steeper than 34 degrees, one in damp
  sand keeps walls over 60; boot sinkage 1.5 to 3 cm in dry sand, 5 to 10 in mud; undisturbed
  slopes steeper than the repose angle do not move; prints under the trees go through the litter;
  bare rock does not print; the snow checks pass unchanged after the move to the shared field.
  Shots: a boot trail across dry sand, damp sand, soil, mud and litter, raster against path traced
  at 100% crop.

## Built (10 Nov 2026)

As designed above. Checks (`docs/bench/ground --test`, all pass): a boot sinks 2.0 cm in dry sand, 0.6 cm
in damp sand, 0.2 cm in dry soil, 1.8 cm in moist soil and 8.0 cm in mud, 3.4 cm through 4 cm of litter;
a press keeps volume (80% to the rim in dry sand, the rest compacted) and so does slumping; a 12 cm
pit in dry sand slumps from 62 to 33 degree walls in 3 s, one in damp sand keeps 61; a pit in mud keeps
63 degrees after 10 s and creeps to 25 after 15 minutes; turned ground dries; a 50 degree undisturbed
slope does not move; bare rock does not print; a body in `ground_deform` prints by itself. The snow checks
pass unchanged on the shared field. `--view=trail --ground=dry_sand|damp_sand|soil|mud|litter` renders
the trail; raster and path traced match at 100% crop. Physics step 2 ms while dry sand settles under a
walker on the CPU here, under 0.1 ms otherwise.

## Print edges off the grid (26 Nov 2026)

A print is stamped into the field texel by texel, each texel pressed by the share of it the footprint covers: a
linear ramp of the signed distance to the footprint's edge, the box-filtered edge of signed-distance rendering
(Green 2007, "Improved Alpha-Tested Magnification for Vector Textures and Special Effects"). The ramp was half a
texel wide, sharper than the surface can carry: the field is drawn back through bilinear (or B-spline)
reconstruction, whose support is two texels, so a wall several texels deep and off the grid's axes came out as a
staircase (ribs down the wall, square steps along the lip; a snow trench 11 degrees off the grid at 6.25 cm texels).

Measured on an ideal 0.5 m wall at 6.25 cm texels, 11 degrees off the grid, the bilinear surface against the ramp it
should show: half a texel 50 mm rms (30 mm wobble of the wall's mid-depth line), one texel 29 mm (10 mm), two
texels 15 mm (none). A wider ramp than two texels softens the wall for little more.

So the edge width follows the print's depth at its centre (GroundDeformField::edge_width, the same in the GPU
stamp): half a texel up to two texels deep, so boots and shallow prints stay crisp; rising to one texel (a pixel's
own box filter) by six texels deep; never past 2 inner - 1 texel, so a narrow print keeps a full-depth core a
texel wide. Two texels was tried first (e453fcf9: wobble gone at mid-depth) but the snow's wall collapse, which
reads faces texel by texel, kept re-cutting its own debris on the wider ramp (debris 1.18 instead of 1.25 of the
wall's snow) and a narrow boot print came out shallow. At one texel the 0.7 m trench at 11 degrees wobbles 10 mm
(from 30) at mid-depth; the snow surface's shader (65d0eab4) straightens the lip and foot it draws.
Snow bench: `--view=strata --trench-yaw=11 --strata-texel=0.0625` (`--trench-probe`, TRENCH_LEVEL=0.1 for the lip).

## Fine triangles where marked (24 Dec 2026)

The middle 8 m of the patch is drawn at the near field's own texel, 1.56 cm, or the wind ripples' cells, 1.25 cm, when
those are on (they are by default): 819,200 of its 1,083,392 triangles, 524,288 of 787,968 without ripples. At a
player's eye height, at 1080p, half of those cover fewer than 4.5 pixels. A graphics card shades whole 2 x 2 quads, so
each pixel shown there was shaded 2.1 times, against 1.3 for the landscape's own ground (lane counts on a software
driver at 960 x 540, where the triangles are smaller still; no graphics card timed yet). They also go through every
pass: depth, colour and its splits, the sun's shadows, motion.

What others do, newest first. Hable (SIGGRAPH 2026 Advances, "Adaptive Tessellation and Subdivision",
https://advances.realtimerendering.com/s2026/content/Adaptive%20Tessellation%20and%20Subdivision_7.pdf) picks each edge's
density by the error the coarse edge leaves, not by its length on screen, and needs 46,500 triangles where an even
grid as close needs 560,100. Epic's advice for Nanite tessellation (forum, September 2025,
https://forums.unrealengine.com/t/nanite-tessellation-usage-recommendation/2663223) is to look for overdraw and to raise
the dicing rate to 3 or 4 pixels. Losasso and Hoppe (SIGGRAPH 2004, geometry clipmaps) stitch a fine grid to a coarse
one with triangles from the coarse side only.

Here the error is known without measuring it: the ground between two vertices of the 6.25 cm grid is a straight line of
the same height map, except where something finer lies on it. So the patch's fine part is drawn a square metre at a time,
the near field's own tiles, and a tile is fine only with one of these on it:

- a print, a rut or water: the near field's tile is active, or was stamped in the last 1.5 s (the read back of which
  tiles hold anything is some frames old); in the near field's last metre, where it fades into the main one, the main
  field's tiles too if that field is finer than the grid; water past 1 mm counts as well;
- wind ripples that show, by blocks of 16 cells;
- open drying cracks (`desiccation_cracks`): the vertices carry their slots, rims and curls as finely as the field's texels
  lie, and the shading only what is finer, so on coarser triangles they would be missing from both;
- the landscape's ledges, when cliff relief is on: where the relief contract (`WorldGround.cliff_share_at`, asked at the
  25 cm lattice's points with any relief) gives the cliffs a share over 0. At 0 no ledge moves a vertex. First this went by the
  ground's slope, a normal's y under 0.80, and 4.2 m round it: the lattice holds the terracettes, whose risers are as steep, so
  a grassy valley slope kept all 64 tiles fine for ledges it has none of. Then it went by cliffs and banks together, which kept
  56 of the 64 beside the valley's stream. Banks don't count now: their smallest slumps and hummocks are 0.7 to 0.9 m across
  (`tm_bk_offset()`), and a chord of 6 cm misses such a curve by under 2 mm for each metre of `bank_relief`.

A tile stays fine for a second after that. The rest is the coarse grid, a sixteenth of the triangles, and the coarse
quads next to a fine tile are fanned to the fine vertices on their edge, so the two share every vertex and no crack can
open. The vertices never change; only the end of the index buffer is written again, when the set of tiles changes
(`RenderingServer.mesh_surface_set_index_count()` draws the part of the buffer in use). A patch over an opening in the
ground stays fine throughout.

The grid itself goes the other way: a block of 4 x 4 of its quads (25 cm across, 50 cm in the outer part) is two
triangles where the ground under it is even and bare. Even: the height lattice (25 cm) keeps its slope to 0.8% over the
block and the reach of its vertices' normals, half a degree of normal and under 0.5 mm of height over 25 cm, 0.3 of a
pixel at 1.7 m at 1080p. Bare: nothing of the list above on it, in either print field, no terracettes (slopes from 0.44)
and not in the rim, where the patch tucks under the landscape. A block next to anything finer is fanned from its centre to
the vertices along its sides.

On rolling ground over a 1 m landscape the patch went from 1,083,392 triangles to 168,328, with one print in the open
to 205,504 (counted without ripples); perfectly even ground would take about 20,000. What stays small there are the landscape's own creases.
Choosing the triangles again takes the main thread 1 to 2.5 ms on the cloud machine, when a print reaches a new square
metre or the patch moves; a frame with no change about 0.04 ms.

**By distance (24 Dec).** In the valley's usual high view the bench counted 1.08 million triangles for a patch the camera looks
at from 130 m: all 64 tiles fine, for the ledges of a 74 degree slope. Two causes:
- The patch hides once its spacing is under half a pixel, measured to one box round all its ground. On a cliff that box is tens
  of metres tall and holds the air beside the wall, camera included. Now the distance goes to the nearest of boxes of 4 x 4 lattice cells.
- What asks for fine tiles never asked how large they are on screen. A tile whose grid quads span two pixels or less
  draws the grid's now; the pixel's normal holds what is finer. Two pixels is the default size Unreal's Nanite tessellation dices to
  (`r.Nanite.DicingRate`). At the default spacing, 1440 lines and 60 degrees that is from 39 m on, so nothing changes on foot.

Settings `ground/patch/fine_triangles_where_marked` and `ground/patch/large_triangles_where_even` (on, read every
frame). `GroundSurface3D.get_patch_triangle_count()` and `get_fine_tile_count()` tell what is drawn. Test: `docs/bench/landscape_edits/patch_tiles_test.gd` (every inside edge
has a triangle on both sides, bare, with prints in one tile, across four and at the rim, and on a crater's wall).
Pictures: `view.gd --raster --patch --ab=ground/patch/fine_triangles_where_marked,ground/patch/large_triangles_where_even`.
The landscape bench prints after its timed frames what both did there: `GROUND_PATCH shown=1 triangles=… triangles_all_fine=…`
(`shown=0`: hidden, none of them drawn; `in_view=0`: outside the camera's view, or its cull box is)
and what each square metre stays fine for (`get_patch_stats()`), and `GROUND_WATER steps=… of=…`, the puddle steps run of
those that could have over the timed frames and what kept the water running (`get_gpu_water_stats()`).

## Where the patch steps on (24 Dec 2026)

On foot the patch moves on by a tile every few metres, and that physics step was the longest of a walk: about 15 ms on
the cloud's four cores in the valley in rain. Clipmap terrain (Losasso and Hoppe 2004) and the paged ground of today's
open worlds keep such a move small by the same three rules, now followed here:

- **What is known stays.** The windows of heights, cells, wear, water and ripples move in place (`ground_shift.h`), a
  `memmove` a row, instead of being copied into a new array.
- **What comes in is read before it is needed.** The heights of the tile a walk comes to next were already read a few a
  step. They are now read on a worker while the physics step goes on, and the step ends them. The main thread never
  waits for a task that has not begun: points nobody has taken by then are read there and then, eight at a time. A
  height source that is a script, that a `TerrainDeformer3D` edits in play or that needs a ray is always read on the main
  thread.
- **What can wait does.** The water over the new strip is asked over the half second after the move, a second at most
  for a patch that moves all the time. The soil under both print fields is packed for the graphics card once, not once
  for each.

Valley in rain, 400 frames at 4 m/s on the cloud's four cores, median of the steps that move the patch, before and after:
the move itself 9.2 to 5.6 ms (print field windows 2.3 to 0.9, cell windows 1.7 to 0.4), the water asked with it 2.0 to
0.6. Reading ahead no longer shows as a part of its own (it was 0.9 ms in one frame of five). The second walk also had
the stones on and slower frames in general. A step that fills the patch for the first time costs what it did.

Counted by `ground_heights_ahead` and `ground_heights_on_workers`. `BERLENGA_SLOW_TICK_MS=6` prints the parts of every
step longer than 6 ms. `docs/bench/ground/walk_cells_test.gd` checks that a walked patch holds what a fresh one would,
with `-- --map` for heights read on workers.
