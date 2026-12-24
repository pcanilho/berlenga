# Steep ranges, snow caps and falls off a face: audit and options (26 Nov 2026)

Question: can the fork make a basin ringed by steep mountain walls with snow on the tops, and a waterfall that leaves
a mountain face part way up and falls free? Answer from the code on main (3157985f), then the gaps with the
established technique for each. Nothing here is built yet.

## Works today

**Steep walls.** `TerrainGenerator3D` (modules/terrain_deform/terrain_generator_3d.h) makes relief from uplift and
erosion, so walls are where geology puts them:

- Where: `TerrainGuide3D` raise/lower/ridge/valley curves and `uplift_map` paint the ring and the basin; touch-up
  `TerrainBrush3D` after erosion, water re-solved (terrain-generation.md "Sculpting").
- How steep: hillslopes fail at `critical_slope` (40 degrees, settable to 80). Hard rock bands (`strata_enabled`, on)
  stand at `strata_cliff_angle` (75 degrees) and keep falls as vertical steps. Glacial stage (`glacial_enabled`, on;
  Herman et al. 2015 erosion on shallow-ice flow) wears U troughs with steep walls, cirques, riegels and hanging
  valleys; troughs fill flat after the ice (`outwash_age`), which is the flat floor a city sits on.
- Drawn: Landscape3D `cliff_relief` refines and displaces faces past ~50 degrees into beds and joint blocks, with the
  same relief per pixel in TerrainMaterial3D; `cliff_ledge_spacing` steps faces; RockField3D cliff kit pillars stand
  on faces from 50 degrees and the terrain recesses under them (`cliff_recess`, Far Cry 5 method, Carrier GDC 2018);
  ledge slabs, falling ledges, scree below. Raster and path traced match (the BLAS holds the displaced faces).

**Snow caps.** modules/snow: `SnowClimate` + `SnowCover3D.bake_climate()` run a WGEN season (Richardson 1981) over
the whole terrain: lapse-rate snow line, orographic precipitation (6%/100 m), slope-aspect melt, SnowSlide shedding
off steep ground (Bernhardt and Schulz 2010; a 60 degree face keeps a thin load), Winstral drift, cornices on
crests. The world tier carries it live and far materials read it (`snow_world_map`, rt_params 50 to 54), so a ring
of peaks shows its snow line from the city in raster and path traced. Thin snow on steep rock lies in patches
(follow-up 56). Avalanches, wind slab, icicles on eaves all exist.

**A fall off a face.** The generator emits falls where rivers cross hard bands or drop off a hanging valley's lip
(`get_waterfalls(min_area, min_height)`, fall lips, notches, plunge pools, gorges). PhysXWaterfalls3D
(modules/water/physx_waterfalls_3d.h) draws contact falls (sheet on the rock, self-aeration, Chanson
1993) and free falls (jet break-up after L_b = 6 q^0.32, Horeni 1956, then a column of clumps), with spray, mist that
wets the rock, the roar, wind drift, and the WorldWater contract. The landscape bench `--hanging` builds a lake in a
side bowl over a glacial trough that drops 316 m free off the lip, on three guides. Flow is per month
(`river_month`), with rain and snowmelt feeding the rivers.

## Partial

- A fall needs a river: `get_waterfalls` defaults to 1e5 m2 of catchment, so the thin ribbon falls off small high
  snowfields (Lauterbrunnen, Yosemite's ephemeral falls) only appear if the caller lowers `min_area`; not tested low.
- Karst springs (WorldCaves resurgences) get their own rivers but sit low on valley sides at the water table, and
  falls are indexed on the river list without karst: a spring never starts a fall.
- Snow caps in summer: the bake runs `start_day`/`days` (1 October for 182 days); a game day in August needs the
  bake run on to it, and nothing carries snow over from year to year (no firn), so high caps can thin or vanish in a
  warm summer where real ones stay.
- `glacial_ice` from the last glaciation is used for erosion and ice-worn rock only; no ice is drawn today.
- Scale: benches run 4 km at 16 m. A ring around a city wants a larger run; cost at that size is unmeasured.

## Gaps and the established technique for each (options)

1. **Falls that start on the face (spring-line and ribbon falls).** Water leaves a wall where a permeable bed
   (sandstone, jointed limestone) sits on an impermeable one (mudstone, shale): a contact spring or spring line
   (Ford and Williams 2007, ch. 7; Snake River's Thousand Springs; Hanging Gardens of the Colorado Plateau). The
   strata model already knows every bed and its hardness; a perched water table per hard band, fed by the band's
   outcrop catchment, gives the spring points along the contact on the face, flow by month. Emit them from
   `get_waterfalls` as a new type ("spring" lip on the face, its `discharge` by month) so PhysXWaterfalls3D draws them
   as it does now; plus a tested low `min_area` for snowmelt ribbon falls that dry in late summer.
2. **Frozen falls in winter.** Falls freeze from the edges inward as flow drops and spray freezes onto the rock,
   building ice curtains and pillars (Gauthier et al. 2013, thermodynamics of ice cascades; icicle growth by
   Makkonen 1988 and the morphogenetic accretion model of Szilder and Lozowski). The snow module's icicle growth and
   the falls' spray field are the two halves; the fall's flow by month and the air temperature drive it.
3. **Living glaciers and lasting caps.** Run the snow bake over more than one year with firn densification so snow
   above the equilibrium line carries over, and draw present-day glaciers with crevasses, seracs and icefalls from the
   ice's flow and strain (Argudo, Galin, Peytavie, Paris and Guérin 2020, "Simulation, modeling and authoring of
   glaciers", ACM TOG 39(6)). The generator's shallow-ice field is the input.
4. **Overhanging walls.** A heightfield cannot overhang; the cliff kit covers faces near vertical, not roofs. Add
   implicit 3D features over the heightfield only where needed (Paris, Galin, Peytavie, Guérin and Gain 2019,
   "Terrain amplification with implicit 3D features", ACM TOG 38(5)), meshed into the same chunks.
5. **A ring-basin bench at city scale.** A `--layout=ring` with guides (a raise ring, a valley basin, one hanging
   valley) at a larger world, to measure generation, memory and streaming cost before a game uses it.

## TODO (Paulo, 26 Nov: nothing yet, start the week of 30 Nov)

- [ ] 5. City-scale ring-basin bench (cost, memory, streaming).
- [ ] 1. Falls that start on the face: spring-line falls from the strata, tested snowmelt ribbons.
- [ ] 3. Year-round caps (multi-year bake, firn) and drawn glaciers.
- [ ] 2. Frozen falls in winter.
- [ ] 4. Overhanging walls.

Order as listed. Research is above; each item still goes through Paulo's pick before building.

## Sources

- Argudo, Galin, Peytavie, Paris and Guérin 2020, https://perso.liris.cnrs.fr/egalin/Articles/2020-glaciers.pdf
- Paris et al. 2019, https://perso.liris.cnrs.fr/aparis/public_html/projects/paris2019_3D.html
- Gauthier et al. 2013, https://hal.archives-ouvertes.fr/hal-01747132/file/Gauthier2013_IceCascadeThermo.pdf
- Makkonen 1988 / icicle growth, https://cambridge.org/core/journals/annals-of-glaciology/article/an-analytical-model-of-icicle-growth/C578E76767318E6AB3E9740F169B151D
- Spring line, https://en.wikipedia.com/wiki/Spring_horizon ; USGS Thousand Springs, https://water.usgs.gov/edu/gallery/gwdischarge-snakeriver.html
- Ford and Williams 2007, Karst Hydrogeology and Geomorphology; Carrier, GDC 2018, Procedural World Generation of Far Cry 5.

## City-scale ring (Paulo picked 29 Nov: "Big valley test, then spring falls")

The target: a basin about 44 km across ringed on three sides by a mountain band 5 to 7 km wide, peaks to about
4 km over the floor, the band's inner side a continuous wall, a 500 m cliff, open to one side where the basin
drains. Everything so far ran on 4 km worlds. What has to hold at ten times the side (a hundred times the area):

- **Generation.** Large-scale terrain from uplift and stream power is run on coarse grids, tens to hundreds of
  metres a cell (Cordonnier et al. 2016 run continents at 100s of m; Tzathas et al. 2024 cycle resolutions; Schott
  et al. 2023 do it on the GPU), and the fine relief is added on top of that grid as amplification (Guérin et al.
  2016, "Efficient modeling of entangled details for natural scenes"; Génevaux et al. 2015). The generator already
  works this way: coarse-to-fine levels, then the detail filter evaluated per point when read. So the question is
  the cell size the ring needs (64 m vs 32 m) and the memory of its per-cell grids.
- **Drawing.** Large terrains are drawn from a quadtree, coarse nodes far away covering many fine chunks: chunked
  LOD (Ulrich 2002), CDLOD (Strugar 2010), geometry clipmaps (Losasso and Hoppe 2004; Asirvatham and Hoppe, GPU Gems 2
  ch. 2), Far Cry 5's terrain (McAuley, GDC 2018). Landscape3D is a flat grid of 64 m chunks with a per-chunk LOD
  chain: at 44 km that is about half a million chunks, each read and measured at rebuild. The bench measures it.
- **Precision.** The path tracer's relative origin snaps to a 64 m grid (#421), so coordinates tens of km out are
  fine for the tracer; raster float precision at 28 km is about 2 mm.
- **Snow.** The climate bake is one grid over the world (256 cells: 220 m a cell at 56 km), so the snow line holds
  but per-face detail comes from the near square and the material.

Bench: `docs/bench/mountain_ring` (generate, report relief and slopes in the band, map, Landscape3D over the whole
world, fly, still). Results below.

### Results (29 Nov, cloud, 4 cores, 56 km world, ring 22 km radius, band 6 km, 60 degree gap south)

`godot --headless --path docs/bench/mountain_ring -- --cell=128 --glacial=0 --gset=...`

| what | result |
| --- | --- |
| Erosion and rivers, 256 m cells (220^2), area passes off | 11 s |
| + detail filter (`detail_enabled`) | 168 s, 1.3 GB |
| + sky occlusion and sun shadows (`sky_cell` 8 m: 7,000^2 cells) | 377 s, 6.1 GB peak |
| + droplet erosion (`tile_erosion_spacing` 2 m: 28,000^2 cells) | over 7 min, killed |
| 128 m cells (439^2), area passes off | 26 s, 1.8 GB |
| Ring | floor at 470 m, peaks 3,350 m over it; band slopes >45: 52%, >60: 5.8%, >75: 0% |
| Landscape3D at 1 m | refused: "grid too large" (cap 256 M vertices, about 16 km a side) |
| Landscape3D at 4 m | rebuild 2.1 s; 47,961 chunks, all drawn as separate instances (46,871 at the coarsest level); flying 200 m/s headless: mean 28 ms, worst 74 ms, level update 6.8 ms a frame; 2.6 GB |

Frame: docs media fork/terrain/ring/ring_128m_raster.png (from the basin floor looking north, raster, 4 m ground).

What does not scale, and the established fix for each:

1. **Ground drawing (LOD and partition).** A flat chunk grid draws every chunk as an instance however far: 48,000
   instances, all LOD work per frame over all of them, and 48,000 TLAS entries for the tracer. Large terrains draw a
   quadtree so far ground is a few big nodes: chunked LOD (Ulrich 2002), CDLOD (Strugar 2010), geometry clipmaps
   (Losasso and Hoppe 2004), Far Cry 5 (McAuley, GDC 2018). Fix: a node quadtree over the chunks, a node drawn as one
   mesh when its error allows, refining to the 64 m chunks only near the camera; BLAS per node kept as now.
2. **Ground data (streaming).** The whole height grid lives in memory and caps at 16 km at 1 m. Fix: heights in
   disk tiles (a region per file, World Partition style cells; Unreal landscape streaming proxies), loaded by
   distance coarse first (the streaming already reads coarse first), the far field from a coarse whole-world grid.
3. **Generator passes that grow with area.** Sky occlusion and sun shadows (8 m), droplet erosion (2 m) and the
   detail filter run over the whole world at fixed metres. Fix: run them per tile on demand around the camera and
   cache the tiles in the world cache (Horizon's GPU placement per tile, GDC 2017; Far Cry 5 bakes per tile), with a
   coarse whole-world version for the far field.
4. **Steep walls need fine cells.** At 128 m the band is rounded peaks: no ground past 75 degrees, 5.8% past 60. The
   4 km benches get their walls from 16 m cells. Fix: a nested fine run (16 m) over the band near the city, its
   edges taken from the coarse run (nested grids, as regional climate and landscape-evolution models nest a fine
   domain in a coarse one), so the walls and the 500 m cliff are real.
5. **Occlusion.** From the basin floor the ring hides everything behind it, but nothing culls by it: raster draws the
   far side. Godot's occlusion culling (Embree, CPU) takes OccluderInstance3D only; terrain is no occluder. Fix: the
   ground's own horizon as an occluder (a coarse terrain occluder mesh, or GPU Hi-Z culling, Hill and Collin, GPU
   Pro 2 / "Practical, dynamic visibility for games", 2011). The tracer needs the far side anyway (reflections,
   shadows), so this is raster only. Foliage and object streaming belong to the optimisation work.
6. **Texturing and shading at range (Paulo, 29 Nov: "very important on whatever mountains we create").** At 56 km the
   faces are seen from 1 to 30 km: material detail must hold up close and not tile far off, within memory. The
   established ways: virtual texturing of the terrain's final shading (Far Cry 4's adaptive virtual textures, Chen,
   GDC 2015; id Tech 5 MegaTexture, van Waveren 2009), macro variation maps and distance-blended texture scales so
   repetition breaks (Frostbite terrain, Andersson 2007; Widmark 2012), and a far colour/normal tier baked per tile.
   Surface textures themselves come from the CC0 textures audit and the shared cliff varnish rule
   (WorldContracts::cliff_varnish_shader_code); this item is the streaming and far tier around them.

### Correction: headless ring runs used a 100 px view (29 Nov)

Headless, the window is 100 x 100 unless the bench sets it, and Landscape3D picks levels for the view's height in
pixels, so every headless ring run above (the quadtree, paged and cache tables) drew far too coarse a ground. The
optimisation thread's drawn runs showed it (16,000 instances and 5 to 9 ms level updates). The bench now sets the
window to `--res` (1280 x 720) and counts the ground settled once nothing is read or built for 10 frames (the last
pick's time is kept while the camera stands still, so it could not tell). The same flags at 720 pixels
(`--cell=128 --glacial=0 --gset=detail_enabled:false,sky_occlusion:false,sun_shadows:false,tile_erosion_enabled:false`,
flying 300 frames at 200 m/s):

| | instances | triangles | level update | mean / worst frame |
| --- | --- | --- | --- | --- |
| 4 m, chunks only (`--tree=0`) | 47,961 | 1.58 M | 7.6 ms | 15.8 / 71.8 ms |
| 4 m, quadtree | 16,197 (4,908 tiles) | 0.55 M | 4.9 ms | 16.1 / 54.4 ms |
| 1 m, quadtree, paged | 24,415 (21,594 tiles) | 0.76 M | 13.3 ms | 79.5 / 140.7 ms |

So the quadtree still cuts instances threefold and triangles nearly threefold at 4 m, but at 720 pixels rugged
ground keeps most chunks at their coarsest level, each its own instance, and at 1 m most draws are small tiles.
Also fixed: while the pool had room, paged streaming read ahead every drawn chunk, including the many drawn too
coarse to use a page, and each new page rebuilt meshes, so a wide view never settled; read-ahead now takes only
drawn chunks one level from needing their page.

Next for drawing: merge same-resolution neighbours into one draw (done: "Fewer draws: batches" below), and look at
the pick's cost per drawn piece.

### Fewer draws: batches (29 Nov, built)

The established technique is batching (merging static draws that share a material into fewer, larger meshes; Wloka,
"Batch, Batch, Batch: What Does It Really Mean?", GDC 2003), applied to the quadtree's pieces as chunked LOD's
own neighbours: four sibling pieces drawn at the same depth (chunks at their coarsest level, or tiles) become one
mesh over their parent's cell, and four such batches again, up to `batch_quads` quads a side (32 by default; 0
turns it off). Each piece keeps its own triangles and edge mask on one shared vertex grid, so the ground drawn is
the same, only the instance count drops. The restriction and the masks are picked first, from the pieces, so seams
are unchanged; chunks with holes or cliff relief still draw alone, and a tile inside a batch keeps its hysteresis.
The merge pass reads dense per-depth slot grids, not hash maps (the first version with hash maps added 3 ms at
4 m and 8 ms at 1 m to the level update).

Check (terrain_gen `--landscape-test`): with and without batches the drawn triangles are identical, from high up
and low down, and the quadtree stays crack-free. Ring at 720 pixels, same flags as above, 300 frames at 200 m/s:

| | instances | level update | apply | mesh builds | mean / worst frame |
| --- | --- | --- | --- | --- | --- |
| 4 m, no batches | 16,197 | 4.7 ms | 1.0 ms | 19,089 | 15.2 / 42.2 ms |
| 4 m, batches | 4,881 (2,068 batches) | 4.4 ms | 0.8 ms | 7,407 | 16.2 / 78.7 ms |
| 1 m, no batches | 24,415 | 13.0 ms | 6.3 ms | 50,926 | 82.1 / 151.1 ms |
| 1 m, batches | 9,091 (3,537 batches) | 12.7 ms | 2.0 ms | 32,072 | 65.9 / 182.5 ms |

The cloud renders on the CPU (lavapipe), where a draw costs little next to shading, so the frame times here say
little about the instance count; on a GPU the count is what the renderer walks per view and per shadow cascade.
The worst frames vary run to run in the cloud. A PC A/B of the fly is queued with the other benches.

Frames from the basin floor (4 m, 640 x 360), batches against none: raster no pixel off by more than 1 of 255 (625
draw calls against 2,347 after culling, 3% more primitives since larger meshes cull coarser), path traced 8 pixels
of 230,400 off by more than 8 (sampling noise from a different instance hierarchy).

### Large-world fix 3: generator passes that grow with area (29 Nov, measuring first)

Timed on the ring (`--cell=128 --glacial=0`, droplet tiles off), with the stage times now in the verbose log:
the core run (uplift, erosion, rivers) is 20 s, sky occlusion 144 s and 4.6 GB, and 100 of the remaining 101 s
were the falls' spray map (4 m over the whole world, 14,000^2 cells), of which the falls list itself
(`get_waterfalls` at 1 ha: 41,000 falls, each reading the ground along its face at 1 m) was most.

Built first, with the same output (the spray map's hash and the falls are unchanged): the spray map reads the ground
only inside each fall's reach and runs in bands of rows in parallel; `get_waterfalls` finds a fall's worn lip
through a cell index, not a scan of every lip, and works the rivers in parallel, joined in river order. Generation
121 s to 34 s.

#### Sky occlusion near the camera (research, 29 Nov)

Today one 8 m grid over the whole world: every node's horizons in 16 directions searched out to 4 km, then nine
harmonics of the sky it sees, uploaded as one texture array. At 56 km that is 49 M nodes: 144 s, 4.6 GB in memory,
about 1.2 GB of texture, and every sky light refresh redoes all 49 M nodes' harmonics.

What is done elsewhere:

- Clipmaps (Tanner, Migdal and Jones, "The Clipmap", SIGGRAPH 1998; the geometry clipmaps of Losasso and Hoppe 2004):
  a fixed-size window of fine texels that follows the viewer, addressed toroidally so a move only rewrites the new
  strip, over a coarse level for everything else. Far Cry 4/5's adaptive virtual textures (Chen, GDC 2015) are the
  same idea with pages.
- Horizons from several resolutions: Timonen and Westerholm 2010 ("Scalable height field self-shadowing") sweep
  coarser data for farther occluders; the horizon search already widens its steps with distance (8% a step), so far
  samples can come from a coarser grid with no change in what they measure.
- Baked world AO at low resolution for the far field, finer near the player: Ghost Recon Wildlands (Ubisoft, GDC
  2017 landscape talks), Horizon Zero Dawn's world data per tile (Guerrilla, GDC 2017).

Plan:

1. A far grid over the whole world at a coarser cell (`sky_far_cell`, 32 m: 3 M nodes at 56 km), baked at
   generation as today. Worlds whose 8 m grid fits a node budget keep the single grid exactly as now.
2. A near window of `sky_cell` (8 m) nodes round the camera (8 km a side), in 1 km tiles computed on worker threads
   as the camera moves: heights at 8 m over the tile and 1 km round it, the far grid's heights past that. A tile's
   horizons and view factor go to the world cache; its harmonics are redone with the sky light as now.
3. The terrain shader reads the near window where it has it (a toroidal texture array, `terrain_sky_near_rect`),
   the far grid elsewhere, blending over the window's last 500 m so no edge shows.
4. Far sun shadows the same way: the sun's horizon map near the camera at 8 m, the far grid's at 32 m.

Check: on a 16 km world (the whole 8 m grid still fits), the windowed result against the full bake: view factor
and horizons within a few percent in the window, raster and path-traced frames compared at 100% crop.

#### Results: sky occlusion near the camera (29 Nov, built)

`TerrainGenerator3D.sky_far_cell` (32 m), `update_sky_focus()`, `is_sky_window_used()`, `get_sky_window_rect()`;
shader globals `terrain_sky_near_map/rect/grid`. Over 16 M nodes at `sky_cell` the whole world is baked at
`sky_far_cell` and 8 x 8 tiles of 128 nodes at `sky_cell` follow the camera (toroidal texture array, faded in
over the window's outer 500 m), built on worker threads, kept in the world cache. Smaller worlds are unchanged.
`get_sky_visibility` reads the window where it has it.

56 km ring (`--sky-check`, cell 128, droplet tiles and sun shadows off):

| | whole world at 8 m (before) | 32 m plus the 8 m window |
| --- | --- | --- |
| sky bake in generate | 153 s | 6.9 s |
| memory after | 4.8 GB (peak 6.9) | 2.1 GB (peak 2.3) |
| window round the camera | | 7.7 s first (64 tiles, in the background), 1 s a tile row as it moves, 0.14 s from the cache |
| view factor in the window | | mean 0.0001, max 0.0009 off the whole fine bake (1,600 points) |

Raster frame from the basin floor (faces 17 to 22 km off, so the far grid): no pixel more than 2 of 255 off the
whole fine bake. The path tracer finds the hills itself and does not read these maps.

Still whole-world: far sun shadows (the sun's horizon map, on the 32 m grid now on a large world) and the spray map.

#### Droplet erosion tiles on a large world (measured 29 Nov, design)

At the defaults (`tile_erosion_spacing` 2 m) the ring's droplet pass covers 28,000^2 nodes: the run passed 13 GB
resident before it was stopped, and the world cache took about 4 GB of tiles (the optimisation thread's run filled
the cloud disk; its 6 to 9 ms level updates came from the same run, and the ring with the pass off settles in 5
frames at 0.7 ms an update). The flow texture is already skipped past 16,384 nodes a side.

The pass is tiled already: each 512 m tile erodes with a 128 m apron from its own inputs, and a node's value is the
tiles over it blended by a smoothstep over the apron. So a tile's result does not depend on when it is computed,
and the pass can run on demand (as Horizon Zero Dawn and Far Cry 5 build world data per tile near the player):

1. Past a node budget (as the sky window), `generate()` keeps the tile inputs, not the results. A tile is eroded
   the first time a height, flow or deposit inside its core is asked for (on the worker that asks, once, others
   waiting), and the blended core (it needs its eight neighbours' raw results) is kept in an LRU pool and the world
   cache. Answers are the same bytes as the eager pass gives.
2. The whole-world consumers that do not need 2 m detail (sky far grid, spray, falls, springs, dunes on a large
   world) read the ground without the droplet delta, so generation does not erode every tile; the fine sky window,
   Landscape3D pages and collision read the full ground. The difference is the droplets' cut, at most
   `tile_erosion_max_depth` (15 m) and mostly under a metre, below what a 32 m grid resolves.
3. Check: on a 4 km world (under the budget) nothing changes; on a mid world forced lazy, heights at random points
   equal the eager pass's exactly.

#### Results: droplet tiles on demand (29 Nov, built)

Built as designed. Past `tile_erosion_on_demand_side` nodes a side (16384, where the rill texture was already
skipped) `generate()` keeps no tile results. A tile's raw result (core plus apron) is eroded on the thread that first
needs it and kept in a pool of 64 (and the world cache, as before). Each tile's blended core (a block) is added up
from the tiles over it in the whole-world pass's order, with its weights, and kept in a pool of 256. Each reading
thread keeps its last block at hand, so steady reads take no lock.

Readers that skip the droplets' cut (only on such a world):
- the generator's own stages after the tiles (dunes to the sky's far grid);
- `get_waterfalls`, read as the spray map's falls already were (before the droplets);
- any grid at twice the tile spacing or coarser, both `sample_heights` and a Landscape3D's 4 m grid and pages
  (such a grid would alias the cut);
- scripts between `begin_far_reads()` and `end_far_reads()`.

Chunk sides next to a page read the page's points, so paged and unpaged chunks still meet. The detail estimate
reads at most about 16 sample chunks there.

Check (terrain_gen `--test`): a 4 km world forced on demand gives the same heights, flow and deposit as the
whole-world pass at 400 points, bit for bit, and the same height grid.

Ring at 720 pixels, droplets on (`--cell=128 --glacial=0 --gset=detail_enabled:false,sky_occlusion:false,sun_shadows:false`;
before this the run passed 13 GB and was stopped after 7 minutes):

| | generate | landscape rebuild | tiles eroded | peak memory | fly mean / worst |
| --- | --- | --- | --- | --- | --- |
| 4 m | 24 s | 0.9 s | 33 | 2.0 GB | 15.3 / 44.5 ms |
| 1 m, empty cache | 26 s | 41 s | 194 | 2.7 GB | 36.7 / 174 ms |
| 1 m, second launch | 25 s | 8.9 s | 82 | 2.8 GB | 38.5 / 177 ms |

At 1 m the ground now carries the droplets' 2 m gullies near the camera, so the 4 m grid misses more and the view
reads and draws finer ground (4.3 M triangles against 0.84 M with droplets off). The 4 m path-traced frame from the
basin floor renders as before (its camera stands on the eroded ground, so it is not a pixel match to the earlier
frames).

#### Far sun shadows near the camera (29 Nov, built)

On a large world the far sun shadows' horizon map used the whole-world sky grid (32 m), so the ground 150 m to a few
km from the camera got 32 m shadow edges where a small world gets 8 m. The same clipmap as the sky window (Tanner et
al. 1998) is applied to the horizon map (the horizon-map method: Max 1988; hull march per sun-aligned line, Timonen
and Westerholm 2010 for the two-level march): an 8 km window round the camera, at `sky_cell` (8 m) in the sun's
frame. Each window line is marched on the 32 m grid from the world's sun side up to the window, then on fine heights
across it, so ranges far outside the window still cast into it. It is built on a worker (on the ring 29 ms of
heights, 19 ms of lines for 1025 x 1025), redone when the camera has moved 2 km or the sun's azimuth changed, and
faded into the whole-world map over its outer 500 m. `TerrainGenerator3D.sun_shadow_window` (on); ring bench
`--sun-window=0` for before/after. Raster only (the path tracer traces the hills itself).

Check, ring at 960 x 540 from the north wall's foot (`--cam=0,1100,-17000 --look=0,1500,-21000 --sun=14,40
--shadow-max=300`): with the window the shadow pockets in the wall's gullies get their edges back
(1,076 pixels change); path traced the pair is the same frame (mean brightness 84.62 against 84.64, the rest sampling
noise from a different number of accumulated frames).

#### Spray map: sparse blocks and a window (30 Nov, built)

The falls' spray map (`terrain_spray_potential`, 4 m cells) was one dense float grid over the whole world: on the
ring 14017 x 14017, 786 MB of floats plus a 196 MB L8 image and the same again as a texture, for a field that is
zero away from the falls. Two established pieces:

- Sparse blocks with a background value: the VDB layout (Museth, "VDB: High-Resolution Sparse Volumes with Dynamic
  Topology", ACM TOG 32(3) 2013; OpenVDB course notes, SIGGRAPH 2013, slides "Terminology" and "Sparsity and
  Efficiency": allocation on insert, unallocated space reads the background, 0 for a fog-type grid). A 2D field
  needs only one level: a table of 64 x 64-cell blocks, -1 for an empty block that reads 0. A block is given cells
  when a fall's reach (its path in plan plus `ext`) can touch it, worked out before the splat, so the parallel
  splat never allocates.
- The texture as a clipmap window (Tanner et al. 1998, as the sky and sun windows above): the whole map when it fits
  2048 x 2048 cells (every small world: unchanged), else 2048 x 2048 cells (8 km) round the camera, block aligned,
  copied from the blocks when the camera leaves the middle half of it. `terrain_spray_rect` is the window; outside
  it shaders read no spray. CPU readers (`get_spray_potential`, the data map's spray channel for plants) read the
  blocks anywhere.

Results on the ring (4 m spacing, cloud): 25,002 of 48,400 blocks hold cells (41,262 falls), so the floats drop from
786 MB to 410 MB and the texture from 196 MB to 4 MB; the run's peak memory from 2,127 MB to 1,597 MB. A window move
copies in 4 ms (parallel over block rows). The full map image and 400 bilinear probes at the falls are bit-exact with
the dense grid (hash fbe33a4c..., probe sum 1352.646120817). `TerrainGenerator3D.spray_window` (on).

#### Fix 4: a nested fine run (30 Nov, built)

Measured first (ring, `--glacial=0`, detail off, slopes sampled every 8 m over the same 4 x 4 km of the north wall
with `--stat=-2000,-24000,4000,8`):

| run | >60 deg | >70 deg | >75 deg | time |
| --- | --- | --- | --- | --- |
| whole world 128 m | 19.8% | 2.2% | 0.17% | 30 s |
| whole world 64 m (band stats at the cell) | 14.8% at the cell | | 0.00% | 3 min, 1.7 GB |
| whole world 32 m (band stats at the cell) | 15.0% at the cell | | 0.01% | 8 min, 2.4 GB |
| 128 m + 8 km nest at 16 m | 23.5% | 1.0% | 0.14% | +62 s |
| 128 m, `critical_slope` 60 | 57.7% | 14.1% | 1.5% | 30 s |
| 128 m, `critical_slope` 60, + 16 m nest | 75.4% | 6.6% | 0.42% | +64 s |
| 128 m, `critical_slope` 70, + 16 m nest | 66.0% | 25.1% | 0.61% | +64 s |

So the grid does not set how steep the walls are: the rock does (`critical_slope`, the hard bands' 75 degrees,
the glacial troughs, which these runs leave off). What the fine run adds is form: spurs, gullies and sharp crests a
128 m grid cannot hold (frames in fork/terrain/ring/nest-*.png). An earlier standalone 8 km test at 16 m read 54%
past 60 degrees, but it drained to one side and got a larger relief scale (2.07 against the world's 1.69): another
landscape, not the same ground finer.

The technique: one-way nesting as limited-area weather models do it (a fine domain inside a coarse one whose edges
it takes: a specified zone and a relaxation zone, one row and four rows as WRF's typical real-data values,
Skamarock et al. 2008, NCAR TN-475, Fig. 6.1; the relaxation is Davies and Turner 1977's), on fixed refinement
patches as in adaptive mesh refinement (Berger and Oliger 1984, J. Comput. Phys. 53; report version 1982, p. 17:
the fine grid's boundary values are interpolated from the coarse grid; integer refinement ratios). Here the patch is the finer levels of our coarse-to-fine V-cycle (Tzathas et
al. 2024) over the nest's rect:

- `TerrainGenerator3D.nest_parent` points a generator at a coarser one that has its result. Its `generate()` takes
  the parent's eroded ground (before the relief scale) and uplift, and halves from the parent's cell to its own (64,
  32, 16 m for a 128 m parent), `refine_steps` at each level. Its edge nodes are outlets held at the parent's heights
  (`TerrainStreamPower` `base_height`), and after every step the ground within `nest_blend` (default two parent
  cells) of an edge is drawn toward the parent's with weight (1 - d/w)^2. Rivers entering over the edges come in as inflows:
  every parent node outside whose steepest way down leads inside brings its drainage area. The rock layers are the
  parent's (its strata time); the ice ages are the parent's (a nest does not run its own glacial stage).
- The parent's `get_height`/`sample_heights` (and so Landscape3D, the sky and sun maps, rebaked when a nest comes or
  goes) read the nest inside its rect, blended into its own ground over the band. A nest publishes no shader
  globals. `hash_result` takes the nests in, so cached pages follow them. Making the parent again lets go of its
  nests; make them again after it.
- Not yet: a nest's water, falls, geology and spray are read from the nest only through its own methods; the
  parent's maps for materials (geology, rock, spray) stay the coarse ones. Next if the nest stays.

## Falls that start on the face: spring lines (29 Nov, Paulo's pick, second half)

Where water leaves a wall with no stream above it, it is groundwater: a permeable bed (jointed sandstone,
limestone, basalt) over an impermeable one (mudstone, shale) holds a perched aquifer, and the water runs along the
contact down its dip and out where the contact crops out on a slope: a contact spring, a line of them along the
outcrop (a spring line or spring horizon). Thousand Springs on the Snake River (water out of basalt beds high on a
canyon wall), the Hanging Gardens of the Colorado Plateau (seeps at the Navajo sandstone / Kayenta contact),
Vernal-style ribbon falls in Yosemite are snowmelt off small catchments instead.

Established methods:

- Flow along the contact: Dupuit-Forchheimer (horizontal flow in a thin unconfined aquifer, gradient of the water
  table ~ gradient of its base where it is thin); on a dipping aquitard the base's slope drives the flow, so routing
  the recharge down the steepest descent of the contact surface is the standard first-order model (Toth 1963 for
  structural control; Freeze and Cherry 1979 ch. 6). Springs sit where that routing meets the contact's outcrop, and
  concentrate at the contact's lows (Ford and Williams 2007 ch. 7; spring sapping: Dunne 1980, Lamb et al. 2006).
- Recharge: the share of the water yield that infiltrates where the permeable bed crops out (the base flow index of
  sandstone and limestone catchments is 0.6 to 0.9, Gustard et al. 1992, UK Low Flow Studies); none through the
  aquitard.
- Seasonality: an aquifer drains as a linear reservoir, Q = S / k (Maillet 1905 recession), so a spring peaks weeks
  after the melt and keeps running in the dry months. Monthly, with the exact solution for constant recharge in a
  month, run to the periodic state.

Plan (in the generator, from the strata it already has):

1. Per cell, keep the strata shift (the band coordinate minus the height), so every band's base contact is a height
   field: y_c = L S - shift.
2. Per hard band: recharge where it crops out (infiltration share x the month's runoff from the climate), routed D8
   down y_c over the cells where the band still lies under the ground; where the next cell has the contact above its
   ground the water leaves as a spring at the outcrop between them. Pits in the contact leak to depth.
3. Linear reservoir per spring (`spring_recession` days) for the monthly flow.
4. `get_springs()`: position on the face, direction, band, flow by month, recharge area. `get_waterfalls()` adds
   the springs on steep faces as falls (`source` "spring"), with the same record as river falls (lip, faces, tiers,
   form, months), so the water module draws them with no change.
5. Snowmelt ribbon falls: the river falls with a low `min_area`, checked on the bench.

### Results (29 Nov)

Built as planned, in `TerrainGenerator3D` (`spring_lines`, on by default; `spring_infiltration` 0.35,
`spring_recession` 60 days, `spring_min_discharge` 0.5 l/s) and `get_contact_springs()` (the oasis `get_springs()`
already had the name). `get_waterfalls()` adds falls from two sources, each walked down the fall line in 1 m steps
to the foot (the last 20 m under 19 degrees on average, or standing water), kept if the drop is at least `min_height`
and at least 0.7 of the run, and built with the river falls' own record:

- contact springs (`source` "spring"): realistic but small. On the bench layouts the hard bands' outcrop catchments
  are narrow, so springs give 0.5 to a few l/s: seeps and dribbles on the face, the Hanging Gardens kind.
- karst resurgences from `WorldCaves` (`source` "karst"): the big face falls (Thousand Springs kind). A resurgence
  set high on a wall leaves straight onto the face.

Landscape bench, `--layout=valley --hanging --karst-stub=face,150,-1250,1.5` (a stub cave system whose resurgence
sits at the top of the tallest drop near that point): fall k0, horsetail, 329 m, 1.5 m3/s, top (415, 389, -1543),
foot (378, 60, -1567), drawn by PhysXWaterfalls3D with no change there. On the 8 km mountain ring bench (128 m cells) the faces are too rounded for a fall
(13 m drop): the walls need item 4 above.

## Large-world fix 1: ground drawn as a quadtree (Paulo, 29 Nov: "All four, ground first")

Which technique: chunked LOD (Ulrich 2002), the scheme Landscape3D already follows inside a chunk (static meshes,
no vertex morph, so each mesh keeps one BLAS; terrain.md, "Classic LOD schemes"), carried above the chunk: the
tree Ulrich builds is what is missing. CDLOD and clipmaps move vertices every frame, which costs a BVH refit, so
they stay out (terrain.md). Unity and Frostbite pick quadtree patches by projected error the same way.

- A node at depth k covers 2^k x 2^k chunks and is drawn as one mesh of chunk_quads x chunk_quads quads, its
  vertices every 2^k grid points: the same vertices a chunk at LOD level k already uses, so a merged node is
  exactly its children at level k in one instance. Leaves are today's chunks with today's levels 0 to k.
- Error per node: the largest gap between its 2^k sampling and the full grid (Ulrich's geometric error), the
  max over its children's level-k errors, kept with min/max height per node; projected error and hysteresis as now.
- Selection top-down from the roots: a node splits while its projected error is over `lod_error`; a restricted
  (2:1) quadtree keeps neighbours within one depth, and the finer side drops its odd edge vertices as chunk edges
  do now, so the ground stays watertight without skirts.
- Instances: one per drawn node, so the 56 km test drops from 47,961 instances to the few hundred the view needs;
  per-frame LOD work walks the tree, not every chunk.
- Streaming fits: a node deeper than COARSE needs only the every-4th-point read the grid already does first, and
  the far field never needs more (which is what fix 2 builds on).
- Kept as is: the chunk meshes, the edge masks, the BLAS per mesh key, holes, cliff and bank relief, collision.

Check: the 56 km ring at 4 m (instances, LOD ms, fly test worst frame) against the table above, and a raster and
a path-traced shot from the basin floor against today's at 100% crop: no visible change near the camera.

### Results (29 Nov, built)

`Landscape3D.lod_tree` (on by default). Tiles exist where every chunk under them is at its coarsest level and has no
holes, so the near ground (fine chunks, cliff relief, holes) is unchanged. The tile error is the tile level's gap
to the streamed 4 m grid plus the chunks' own 4 m error (the triangle inequality through the 4 m surface), so it
needs no full read. Crack check (terrain_gen `--landscape-test`): every inner edge shared by two triangles from
high up (28 tiles) and low down.

The pick is top-down too: where a tile's worst chunk error at its nearest point is under the stricter threshold,
its chunks skip the per-chunk pick, the floors near unread chunks are worked out directly and the one-level rule
spreads from the chunks left (a work list instead of sweeps over the whole grid).

56 km ring, 4 m spacing, headless, flying 600 frames at 200 m/s (`--landscape --spacing=4 --fly=600 [--tree=0]`):

| | chunks only | quadtree |
| --- | --- | --- |
| instances drawn | 47,961 | 1,680 (1,183 tiles, depth 8) |
| triangles drawn | 1,555,376 | 71,920 |
| meshes built while flying | 67,630 | 6,523 |
| mean / worst frame | 25.9 / 77.4 ms | 20.7 / 37.2 ms |
| rebuild | 2.1 s | 2.1 s |

(Before the top-down pick the chunks-only pick took 5 ms a frame.) The frame time left is mostly reading chunks in
full and building their meshes as the camera moves, which fix 2 takes on.

## Large-world fix 2: ground heights from disk tiles (research, 29 Nov)

What the shipped engines do:

- Frostbite (Widmark, "Terrain in Battlefield 3", GDC 2012): every quadtree node, not only the leaves, carries a
  payload (heightfield tile 133 x 133 x 2 bytes, z-compressed), so coarse nodes are the far field and the cost is
  "mostly independent of terrain size". A node needs its payload when its priority (screen pixels per texel) is over
  1; closer and larger first. Payloads live in fixed atlases (heights 2048^2); the shipped resident set was 32 MB.
  Where a fine payload is missing an ancestor's draws (CLOD smooths the switch).
- Activision ("Large Scale Terrain Rendering", Advances 2023): a virtual height map: 144 pages of 64 x 64 plus a
  2 px border, a cache of about 1.3 MB with an 8 KB indirection table, pages by distance to the camera, the cache
  always full. On disk a predictor plus an error stream (43 to 60% of the source), about 1 ms to decode a page.
- Unreal World Partition and landscape streaming proxies: the same split, regions streamed by distance, a merged
  coarse proxy for the far field.

For us (56 km at 1 m is 3.1 billion heights, 12.5 GB as floats):

1. The resident set is a page per chunk ((chunk_quads + 1)^2 heights) in a fixed pool, nearest and most needed
   first (the `need` order the streaming already has), evicted least recently used; a page table per chunk.
2. The far field never needs pages: the tile tree (fix 1) draws from a coarse pyramid kept whole, one grid per
   tile depth at its own spacing (at 1 m and 5 levels, 16 m points: 3,500^2 = 49 MB for 56 km, the rest a third
   of that). Reads of a missing page fall back to the pyramid, as Frostbite draws an ancestor.
3. Pages come from the generator's `sample_heights` (with fix 3's passes per tile) and are kept in the world cache
   (world_cache.h, on disk, keyed by the inputs), so a second launch reads them instead of computing; 16-bit
   heights with a per-page offset and scale (Frostbite's 2 bytes a height) halve the disk and pool.
4. `_h()` goes through the page table (one lookup), so meshes, normals, relief and collision read the same data.

Check: the 56 km ring at 1 m (refused today) builds, flies with a bounded pool, and a raster and path-traced
frame from the basin floor match the 4 m run's at 100% crop where both have pages.

### Results: paged heights (29 Nov, built)

`Landscape3D.height_pool_mb` (512). Streamed from a generator, a grid larger than the pool is paged: the 4 m grid
(every 4th point) is kept whole, a chunk's full heights are a page held only while the view needs it (or read ahead
near the camera while the pool has room), the least recently needed dropped first, never one drawn finer than the
4 m grid or whose 4 m estimate would make the view read it straight back. Height reads go through the page or the
4 m grid (bilinear, as the grid was filled before), so meshes, normals, relief and collision read the same data.
The pick's per-chunk state is sparse: only the chunks near the view are visited and reset each frame, and the tile
restriction checks neighbour cells, not every chunk along a tile's side.

56 km ring, headless, flying 600 frames at 200 m/s:

| | before | paged |
| --- | --- | --- |
| 1 m spacing | refused ("grid too large") | 765,625 chunks, 2.8 GB, 4,846 instances, mean 31 ms, worst 148 ms, pick 2.8 ms |
| 4 m spacing | 2.6 GB, mean 20.7 ms, worst 37 ms | 1.8 GB, mean 14.8 ms, worst 67 ms, pick 1.7 ms |

At 1 m the frame left is reading pages (the generator's samples) and building their meshes as the camera moves:
the world cache keeping pages on disk (next) and fix 3 take that on.

### Results: pages in the world cache (29 Nov, built)

Paged heights are kept in whole steps of 1/256 m (at most 2 mm off, the same whether computed or read back, and
the 4 m grid and the pages agree on the points they share). The 4 m grid is read in blocks of 256 x 256 points and
each chunk's page is one piece; both go to the world cache (`world_cache.h`) as row differences, zstd-packed, under
a hash of the generator's properties and result and the grid's placement. A second launch reads them instead of
sampling the generator. The cache now spreads its pieces over 256 folders, since a world at 1 m can hold hundreds
of thousands. `get_stats()` adds `pages_loaded` and `pages_computed`.

56 km ring at 1 m (`--cell=128 --glacial=0 --gset=sky_occlusion:false,sun_shadows:false,tile_erosion_enabled:false
--landscape --spacing=1 --fly=600`), empty cache then a second launch:

| | first launch | second launch |
| --- | --- | --- |
| Landscape3D rebuild | 102 s (reading heights 77 s) | 9.6 s (reading heights 0.5 s) |
| fly 600 frames, 200 m/s | mean 43 ms, worst 130 ms | mean 34 ms, worst 149 ms |
| on disk | 17,280 pieces, 312 MB (about 1.5 bytes a height) | |

Check (terrain_gen `--landscape-test`): a paged ground built from an empty cache and the same ground built again
from the cache draw the same triangles. Frames from the basin floor (4 m, paged, 640 x 360) against the ones before
the cache: raster no pixel off by more than 24 of 255, path traced 0.007%. The worst frame is now mesh building as the camera moves (14,000 builds in
600 frames); fix 3 and moving the mesh builds off the frame are next.

## Item 6: the far forest band on the ground (30 Nov, built)

Past the reach of the plant bands (5 km) the forest has to stay on the ground or the ring's lower slopes turn bare
grey. Serious Sam 4 (Croteam, GDC 2019, "Rendering of the Large Open Worlds") splats the forest "into terrain at
distance beyond forest imposters": the terrain shader takes the forest's colour from a coarse map. The canopy map
contract (far-ring-occlusion-streaming.md, "Canopy map (contract, 30 Nov)") gives that map: VegetationField3D
publishes `terrain_canopy_map` (closure, top height, conifer share, leaves on), `terrain_canopy_color` (crowns seen
from above) and `terrain_canopy_rect`.

TerrainMaterial3D `canopy_far_enabled` (on), `canopy_start` 5000 m, `canopy_fade` 1000 m, `canopy_shade` 0.8:

- Past `canopy_start` the ground's albedo fades to the crowns' colour by closure, roughness to 0.9, specular 0.35.
- The normal tilts by the gradient of the canopy top (64 m x G x closure) from four neighbouring texels, so stand
  edges catch the sun or fall into shade instead of reading as paint.
- Snow lies on conifer crowns by the conifer share (a quarter of the ground's snow).
- No map (rect zero) leaves the ground as it was.

Ring bench `--canopy-test` publishes a stand-in map (forest below 2,600 m on slopes under 50 degrees) to see the band
without a field; `--mset=canopy_far_enabled:false` for the off frame. Next: `canopy_start` should follow where the
tree forms actually end (a reach global from the vegetation side), not a fixed 5 km.

Built 30 Nov: `VegetationField3D.get_tree_reach()` (the farthest canopy species' reach: its range, times
`far_reach` when its thinned tail streams) is published with the canopy map as the global `vegetation_tree_reach`;
`TerrainMaterial3D.canopy_start_from_trees` (on) makes the band whole there, fading in over `canopy_fade` or half the
reach, whichever is shorter; `canopy_start` only without a published reach. The canopy map already covers the whole
data map (at most 2048 cells a side: 27 m over 56 km). Ring bench `--tree-reach=M` stands in for a field.

Serious Sam 4's own tiers (GDC 2019, "Vegetation Rendering Subsystems"): near trees, then "forest imposters" (one
two-triangle quad per tree, 8 directions blended, albedo, normal, AO and depth so they shadow), then the forest
"splatted into terrain at distance beyond forest imposters". Here the band now starts where the meshes stop, a few
hundred metres out, with no impostor tier between: from there to the horizon the forest is colour and shading on
the ground, with no silhouettes. An impostor tier from the trees' reach to a few kilometres is the next step.


## The scaly pattern on the nest's lower faces (30 Nov, traced, not fixed)

Seen on the 16 m nest's lower faces (and in a plain 16 m world): rows of cell-sized steps along every gully side.
It goes with `--no-strata`, so it comes from the hard and soft bands. On a 16 m grid a 32 m hard bed on a 60 degree
face is one or two cells wide; each cell takes the rock at its centre, so contacts follow the grid and every chute
steps at every bed in line with its neighbours.

Tried: the bands' contact widened to each cell's height span (filtered procedural patterns, Ebert et al.,
Texturing and Modeling, "Antialiasing"), on hillslopes, then also on chutes up to ten times the channel head's area,
with rivers keeping the point sample so falls still step. The coarse world barely moves (relief scale 1.294 to
1.283), but the steps stay in the hillshade: the rivers' own point sample still cuts them. Not pushed.

Next: treat the bands as a sub-cell profile along each river (the rock a river crosses within a cell, as in layered
rock stream power models, Forte et al. 2016; Perne et al. 2017), or keep beds thicker than two cells' height span.
Any fix changes worlds with strata (on by default), so it goes to Paulo with before and after.

## Ground update in the 56 km ring: what never settled (30 Nov)

Ring bench `--still=N`: the camera held still, per 60 frames the picks, occluder builds and uploads, mesh builds and
pages. The level picks do settle (none after about 240 frames from a cold start, 120 after a fly); `update_usec` in
the stats is the last pick's time and stays put afterwards, it is not paid every frame. What did not settle was the
ground occluder (far-ring-occlusion-streaming.md step 1):

- On a build without occlusion culling (no raycast module) the rendering server gives no occluder, which read as
  "not built yet", so all of it (765,625 chunks) was worked out again every frame: 22 ms a frame for nothing. Now
  `Landscape3D` notes that and stops.
- Elsewhere it was worked out in full once a second while chunks streamed in, and every rebuild sent the mesh to the
  rendering server, which rebuilds the occluder's BVH from it.

Fix: the occluder keeps each cell's lowest ground and hole flag between builds and works out again only the cells a
changed chunk reaches (the chunks are marked as their heights, bounds or holes change), as clipmaps and virtual
textures update only what moved (Tanner et al. 1998; Barrett, "Sparse Virtual Textures", GDC 2008). The mesh goes
to the rendering server only when a vertex or a hole changed. 56 km ring: a build 22 ms to about 1 ms, no uploads
once settled; after a 600 frame fly and after the still run `check_occluder()` matches a build from scratch
exactly, so culling (and every frame) is unchanged.

A pick while the camera moves (30 Nov): timed by stage (get_stats pick_parts_usec), the quadtree tile pick took
20-26 ms of 24 ms under lavapipe, mostly its restriction (no drawn tile beside a piece two levels finer), which
scanned every tile until nothing changed with a hash-set lookup per cell and depth. It is now a worklist (de Berg
et al., "Computational Geometry", ch. 14, balancing a quadtree: each tile checked once, again only when a neighbour
splits) over a dense byte grid per depth; check_pick() matches a full scan on every check of the ring fly. Without
a renderer competing for the cores (headless): the whole pick 14 ms, tile pick 10 ms (restriction 6, walk 2.4,
edge masks 1.3), about 24,000 checks and 500 splits a pick.

Then the remaining hash lookups went to dense grids too (the worklist's position map, the shown tiles, the
no-merge marks and the holed chunks): the whole pick 6.7 ms headless, tile pick 4.1 ms (walk 1.4, restriction 1.5,
edge masks 1.2), batches 1.5, tree walk 0.9; check_pick still matches. Picking only where the view changed, first
step (ROAM, Duchaineau et al. 1997, keeps each split until its error bound is crossed): every threshold the pick
compares against records how far it is from flipping, and a move smaller than the smallest margin skips the pick
(stat pick_skips; check_pick_fresh() compares the held pick with a fresh one). The margin is a few centimetres in
the ring, so a flying camera never skips; it saves the pick for a still or turning camera. A true per-subtree
pick (re-walk only the subtrees whose margins the move crossed) is the next step if the 6.7 ms still matters.


## Forest impostor band (Paulo, 30 Nov: "Yes, impostor band to a few km"; built)

What it is, in the established engines:
- Serious Sam 4 (Croteam, GDC 2019, "Vegetation Rendering Subsystems"): near trees, then forest imposters (one quad
  per tree, 8 view directions blended, albedo, normal, AO and depth, so they cast and take shadows), then the forest
  splatted into the terrain past them.
- Octahedral impostors (Ryan Brucks, "Octahedral Impostors", 2018): views over the hemisphere in an octahedral atlas,
  the nearest three blended. Already `PlantGenerator.make_impostor`.
- The tail it continues is the streamed trees' own inverse-square thinning with widened survivors (Cook, Halstead,
  Planck, Ryu, "Stochastic Simplification of Aggregate Detail", SIGGRAPH 2007), and the far form baked from each
  species' crown hull (Livny et al. 2011; trees.md 9b).

Built: `VegetationField3D.far_trees` (on) and `far_trees_range` (4000 m). While the field streams, each canopy
species carries on past where its streamed trees end (where its tail starts fading, three quarters of its reach, or
the stream radius when that comes first) as one impostor per tree, baked once per species from its crown hull.
- Placement: the canopy map's shade per cell and species, k = -ln(1 - shade), as crowns at random (Poisson):
  n = k A / (a o) trees for crowns of area a and opacity o, each at a hashed spot.
- Density: a tree is kept while its hashed rank is under the tail's own (d0 / d)^2 less what the tail itself still
  draws there (`_far_keep`), so the density carries on across the seam; survivors widen as the tail's do (at most
  1.6x, a third as much upward). Past 3/4 of the range they fade out onto the ground's canopy band.
- Tiles: the far shell's nested tiles (4x per level), rebuilt at a band edge when the centre moves a cell, else past
  a tenth of their distance; within the stream budget.
- Path tracing draws the crown hulls instead of the impostor cards (real geometry for shadows and sky).
- `get_far_tree_count()`. Vegetation bench `--far-trees[=off]`: a 4 km valley of cone conifers streamed 150 m round a
  camera 30 m up, 785 far trees to 2 km (raster and path traced frames). Landscape bench `--forest-radius=M
  --far-trees=0` for the before frame in the showcase (too heavy for the cloud with the forest streamed).
- `PlantGenerator.make_impostor` now bakes a `BaseMaterial3D`'s albedo colour and texture (it read only the plant
  shader's parameters, so standard-material meshes baked white).

Seasons (30 Nov, built): broadleaves follow WorldWeather.season_at as the canopy map does, per 100 m height band
(TreeGenerator.get_leaf_season: leaf-out, autumn colour, leaf fall). The crown hull now records its leaf colour in
leaf and this season, its lobe vertex count (meta `tree_far_hull_leaf`, `tree_far_hull_leaf_full`,
`tree_far_hull_lobe_vertices`); the far trees recolour its lobes with the hull's own formula (in leaf, toward the
autumn colour at its brightness, toward the bare crown's bark colour), one look per distinct colour (at most 8 a
species), each tree taking the look of its band, and bake again when the season moves. Vegetation bench
`VEG_FAR_BEECH=1 VEG_FAR_SEASON=winter|autumn --far-trees`: autumn 3 looks up the valley sides, winter bare. Like the
streamed hulls, a bare crown kept its shape (twig colour, not a thinner crown), fixed next.

Bare crowns thin (30 Nov, built): SpeedTree's seasons pick each leaf node's state by chance (Unity SpeedTree Modeler
manual, "Seasons": "the Season system simply changes the probability that each material will be selected"), so a
crown loses its leaves element by element rather than fading. The far trees do the same to the hull's lobes: each
kept while a hashed rank is under the crown's cover share with its leaves on, leaves and wood under Beer's law
(k 0.5, leaf area index 5, winter wood area index 0.7 as measured in temperate broadleaf stands, Breda 2003, J. Exp.
Bot. 54), so a bare crown keeps about a third of its lobes, in twig colour. The lobes are dropped from the index
buffer (real geometry, the same for raster and path tracing; no alpha, no discard). Meta `tree_far_hull_lobe_keep`
records a hull's share, so a hull the trees thin themselves is thinned only by the rest. The streamed far hulls
(TreeGenerator's crown hull, grown at the generator's season) are the trees thread's to thin the same way.

Lean (30 Nov): the hero aerial at a 1500 m forest radius ran out of memory in the cloud with far trees on (12.75 GB
against 11.3 GB). The band now keeps one MultiMesh per species and look for all its tiles (the tiles hold only
their transforms), instead of one per tile, species and look (thousands of small buffers), and bakes a look's
impostor only when a tree first uses it, so species absent from the band cost nothing. The same autumn frame
differs by 0.1/255 on average. A shared impostor atlas for all species (one material) is the next step if
textures still weigh: about 2.8 MB a look now.

The far trees take the trees thread's thinned hulls (9e17fdd8: TreeGenerator.crown_cover_share, lobes hashed by
their counter) and lay the lobe indices again from lobe 0's faces, so a band leafier than the generator's season
gets back the lobes its hull dropped.

Skyline trees in the band (14 Dec, built). The research of 6 Dec (impostors-hlod.md, newest first: Unreal 5.9
Nanite Foliage and Impostor Baker, Simplygon 2026, Wu et al. CGF 2025) still holds for the form; what the band
lacked was outline. A simplified far view keeps silhouettes (Luebke and Erikson 1997; Sander et al. 2000), and for a
ring of forested mountains seen from a basin that is the crowns along each ridge against the sky, which the band's
inverse-square thinning and its fade onto the ground band (colour, no outline) both remove. The streamed tail
already keeps its skyline trees (trees.md 9c); the band now does the same: a tree its thinning or fade would leave
out stays, unwidened, where its crown top is on the skyline from the stream centre (`_on_skyline`, the same test:
no ground behind rising over the line of sight, no canopy as tall in front), to the band's end. Inside the streamed
tail's reach the tail keeps its own. The test samples the ground up to 2.5 km behind the crown; for the band a line
that leaves the data map first counts as hidden (nothing is known past the edge), so world edges keep fewer, never
more. Tiles are built again when the eye moves a tenth of their distance in any direction (a higher eye sees another
skyline). Species meta `far_skyline` = false thins them too; `get_far_tree_skyline_count()`.

Vegetation bench `--far-trees`, `VEG_FAR_RIDGE=1` (a 70 m ridge across the valley 1.1 km out, 8 km world),
`NO_SKYLINE=1` for the before: 822 far trees without, 4,738 with (3,916 on the skyline, the crest's front 50 m or so).
The plain valley (4 km map, its rims at the map's edge) is unchanged: 782 and 0.


## Measured parameters audit (Paulo, 30 Nov: every physical value from measured data)

Each physical value these systems set, its measured source, and the gap. Ring bench `--check-params` asserts the
sourced ones against their ranges (PASS/FAIL per value).

| Value | Was | Now | Source | Gap |
| --- | --- | --- | --- | --- |
| `spring_infiltration`, share of the yield that recharges a permeable band | 0.35 | 0.75 (Paulo, 1 Dec: "Yes, use measured 0.75"; on the ring contact springs 796 to 1,250, falls starting at one 354 to 679) | base flow index of permeable sandstone 0.70 to 0.80 (Institute of Hydrology, Low Flow Studies Report 3, 1980, table 3.3; oolitic limestone 0.85 to 0.95, chalk 0.90 to 0.98, Millstone Grit 0.35 to 0.45) | the bands are one generic hard rock; a per-lithology value would follow the strata |
| `spring_recession`, days | 60 | 60 | Maillet coefficients 0.003 to 0.043 a day (23 to 333 days) for contact springs in hard rock (Gargini et al. 2021, Hydrogeology Journal 29); chalk about 104 days (Wesselink and Gustard 1992) | inside the range |
| `spring_min_discharge` 0.5 l/s | 0.5 | 0.5 | none: a cut for what is drawn as a fall, not a physical value (Meinzer's 1923 classes put the 5th magnitude at 0.63 l/s, a classification, not a measurement) | none needed |
| TerrainMaterial3D `canopy_specular` (far crowns' F0) | 0.35 in the shader (F0 0.020, n 1.33, water) | 0.42 property (F0 0.028) | leaf material n about 1.4 (PROSPECT, Jacquemoud and Baret 1990) | |
| `canopy_shade` 0.8, far crowns' roughness 0.9 | | | none | forest visible albedo from measured canopy reflectance would set both (PROSAIL-type canopy reflectance); not yet sourced |
| snow on far conifer crowns, a quarter of the ground's snow, snow albedo 0.8 | | | none | canopy interception (Hedstrom and Pomeroy 1998) gives the load; the share seen from afar is not a measured quantity yet |
| bare crown cover share (k 0.5, leaf area index 5, winter wood area index 0.7) | | | Breda 2003, J. Exp. Bot. 54 | sourced |
| ring `--rock` 60 degrees (soft rock's critical slope) | | | Paulo's pick for the walls; Selby's rock mass strength classes (Selby 1980, Z. Geomorph. 24) give the equilibrium slopes per class, not read yet | a strength class per band would tie angles to data |
| fall walk: foot where the last 20 m average under 19 degrees, drop at least 0.7 of the run | | | none | a geomorphic waterfall definition (gradient threshold) would replace both |

Pictures of their own leaves (24 Dec): through a long lens the hull's impostor read as a ball, and duller than the tree.
Each species' crown is now baked from its leaves and twigs (`PlantGenerator::crown_picture()`: the octahedral impostor
of impostors-hlod.md, 8 x 8 views of 128 px, the light between its leaves kept as there). One picture serves every
season: the shade atlas holds the leaves' share of each texel's colour and the cover of the wood alone, so the shader
turns the leaves and lets them fall by the same season numbers as the hulls. The bake (6 to 20 s a species on four
processor cores without a graphics card) runs on a worker while the hull's impostor stands in, once: the world cache
keeps it (`far_crown_pictures_v1`). `--verbose` counts it: `FAR_TREES n of m drawn as pictures of their own leaves`.
A season whose crown is leafier than the tree that was grown keeps the hull, as leaves cannot be added to a picture.
Path tracing keeps the hulls, which cast shadows.

The far trees' tiers, fades and ranges are rendering choices, not physical values.


## The cone chain east of River0 in the valley (22 Dec, plain bug, fixed)

Five or six conical mounds 15 to 20 m tall at about x -100..60, z -100..-20, drawn as terraced cones. Present with
`--tiles=0` and on main, so the base relief makes them, not the rivers or the erosion tiles.

**Cause.** Each is one node of the 16 m grid standing about 14 m over its side neighbours, on a diagonal line
(the D8 receivers run diagonally there). The nodes drain nothing (256 m², one cell), carry soil and 17 to 43 m of
sediment, no rock. They sit where uplift balances hillslope diffusion on the explicit 5-point stencil: a lone node
of height Δ over its four neighbours loses 4 k_d Δ / dx² a year, so it stands at Δ = U dx² / (4 k_d) = 0.0023 x 256 /
0.04 ≈ 14.7 m (bench uplift about 2.3 mm/yr there, k_d 0.01 m²/yr, Culling 1960; Roering et al. 1999 for the
critical slope), held only by the talus limit along the receiver, tan(critical_slope) x dx = 13.4 m. A feature one
cell wide is below what the grid can sample (Shannon: two samples a wavelength), so neither the solver nor the cubic
reconstruction can give it a shape: the reconstruction draws a cone at about 48 degrees, and Landscape3D's cliff
relief (ledges on faces past about 50 degrees, gated by slope alone) draws its terraces.

**Fix.** `TerrainGenerator3D.knob_limit` (on): after the solve, a node of soft ground (hardness under 0.5) over three
or four of its side neighbours by more than tan(critical_slope) x dx / 2 is held at that height over the highest of
them: the most a hill two cells wide can stand at the critical slope. Knobs beside a channel (any 8-neighbour at
`strata_channel_area` or more) are the river's own form and stay; hard rock keeps its stacks and walls; crests
longer than one cell (walls, a lake's rim) are not knobs. `get_last_spikes_capped()`.

Valley bench: 12 nodes lowered on the 4 km map, 4 in the chain (42 to 37.8 m and the like), 3 near (-270, 100), 5
by the big fall's gorge (up to 10 m, the fall's height 329 to 328 m). Lakes (450 / 89 / 60 m), 20 rivers and 7 falls
unchanged. Over the mounds the steepest face goes 48 to 43 degrees and the share of ground over 40 degrees 8.6 to
0.9 %. Bench flags `--height-probe=x0,z0,w,d,step,path` (raw heights, drainage, sediment, geology) and
`--gen-set=prop:value,...` (`knob_limit:false` for the before).

Left: cliff relief draws ledges on any face past about 50 degrees, soil or rock; gating it by exposed rock
(rock_exposure) would keep ledges off steep soil anywhere else.
