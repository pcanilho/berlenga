# Landscape3D: run-time height edits (craters, trenches, earthworks)

Issue 612. `Landscape3D` could only change its ground by a full `rebuild()` or through a source's touch-ups (which run
the generator's stages again: about 0.75 s a stroke on a 1 km world). Games need small changes while they run: a
shell crater, a dug trench, a filled ditch. This note is the research and the design; off by default (no edits, no
cost).

## What shipped engines and papers do (latest first)

- **Delta Force (GDC 2025, Jiao Hang, "Performant high-quality terrain and biome").** Bomb craters and burnt ground
  are visual only: damage is kept as vegetation health in clipmap channels (0.9 to 1 marks burnt plants); the
  heightfield, its collision and the virtual texture are never edited at run time.
  [slides](https://media.gdcvault.com/gdc2025/Slides/Jiao_Hang_Delta+Force+Performant.pdf)
- **Battlefield 6 (2025).** EA's own write-up names terrain deformation among the systems whose physics was reworked,
  with no technique given. [ea.com](https://www.ea.com/en/news/how-battlefield-6-redefined-destruction)
- **Unreal Engine 5.5 / 5.6 Landscape edit layers.** Editor only: their data is stripped when cooking (Epic's answer on
  the forum); layers blend in order with a per-layer alpha, a negative alpha subtracting. A shipped Unreal game that
  digs at run time writes the heightmap itself (`FHeightmapAccessor`) and rebuilds the touched components' collision.
  [docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/landscape-edit-layers-in-unreal-engine),
  [forum](https://forums.unrealengine.com/t/do-edit-layers-in-ue5-5-exist-at-runtime-or-must-they-be-collapsed-baked/2653218)
- **Measured cost of that route (Blekinge thesis 2020, UE 4.24, after Aquilio et al. 2006).** Per edit on one 255 x 255
  component: 3.4 ms heightmap update without collision, 7.9 ms with; 3 x 3 components 35 to 42 ms. The cost scales with
  the component, not the edit, so only single components meet 30 fps.
  [thesis](https://www.diva-portal.org/smash/get/diva2:1440337/FULLTEXT01.pdf)
- **Battlefield 3 (Widmark, GDC 2012, Frostbite).** Destruction everywhere on a heightfield: a destruction depth map and
  the physics material map set crater depth and width; destruction is a channel of the procedural virtual texture,
  whose tiles are composited on the GPU and only the dirty areas' indirection is updated; a node with a new crater is
  prioritised for payload updates. The same structure as ours (VT pages baked on demand, chunks with LODs).
  [slides](https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/gdc12-terrain-in-battlefield3.pdf)

What carries over: edits as a layer over the source ground (Unreal's layers, Frostbite's destruction map), applied
to the pieces it touches only (components, nodes), with the virtual texture re-baked for the dirty area only and
collision rebuilt per piece. What does not: Unreal's cost per whole component. Our chunks are 64 quads and already
re-mesh per (chunk, level, mask) on workers, so an edit costs its own chunks only.

## Design

### The edit layer

`Landscape3D` keeps a sparse layer over its grid: tiles of 64 x 64 grid points, each holding the height offset (m,
float) and two ground marks (disturbed soil, scorch; 0..255) and the plant clearing (a kind bit per point). Only
tiles an edit touched exist. The layer is the run-time state; the source (generator, height image) never changes, so

- the world cache keeps its pages: they hold the source's heights and the layer goes on top whenever a page or a
  block of the 4 m grid comes in (from the cache or computed), on the main thread at the safe point or on the worker
  that reads it, before it is measured;
- saving the layer saves the ground exactly: `height_edits` (stored with the scene) is the tiles' bytes, and loading
  them back gives the same floats at every point, so the same meshes, collision and contracts.

Every height the grid holds is "the source's (or its interpolation) plus the layer's offset there". Each place that
writes heights adds it: rebuild's reads (4 m grid, blocks, rough blocks, full grid), the chunk page reads, the block
reads, and touch-up refreshes.

### Applying an edit

`edit_heights(rect, heights, mode, weight, marks, clear)`: `rect` in world x z, `heights` an `Image` (`FORMAT_RF`,
NaN leaves a point alone) sampled bilinearly over it, `mode` one of ADD, SET, LOWER (min with the ground: dig to a
level), RAISE (max: fill to a level), as `TerrainCarveBrush` has them (Unreal Landmass's blend modes). `marks` an
optional `Image` whose r is disturbed soil and g scorch (0..1), painted with the edit.

Edits queue and are applied at the landscape's safe point, between worker batches (the mesh, page, block and tile
jobs read the grid): the next frame no batch runs, or after 3 frames by stopping the mesh batch (its meshes are made
again) and waiting for the page reads, as a touch-up does. `flush_edits()` applies them now. Applying:

1. The new offsets go into the layer; ADD adds, SET/LOWER/RAISE work out the offset from the source's height at the
   point (the paged grid's 1/256 m step, as its pages hold it).
2. The grid is patched by the change in offset: the full grid, or the 4 m grid and every page over it.
3. The chunks over the points and their neighbours (normals) are measured again (errors, range, steep cells), their
   generation bumped (new mesh keys: new meshes on workers at every level as drawn, each with its own BLAS under path
   tracing, matching edges by the edge masks as always), their collision tiles rebuilt (PhysX heightfields with the
   PhysX module), the occluder cells marked, the quadtree tiles' stats refreshed.
4. The virtual texture pages over the area bake again (only those), the relief and cliff maps redraw the area only
   (`terrain_cliff_map`), `WorldGround.relief_changed` and `exclusions_changed` fire for the area, and the node
   emits `heights_edited(rect)` for navigation grids and placed objects.

### Contracts

- `get_height()` reads the grid, so it has the edit once applied.
- `WorldGround.relief_at` is "the drawn surface over the heightfield placers read" (the source's). The landscape adds
  the layer's offset there, so plants, grass, stones and ground detail that set themselves at the heightfield plus the
  relief sit on the edited ground (the rock field's readers no longer skip the relief where its share is 0). The
  relief map's r carries it too. Its state hash (`contract_relief_state`) includes the layer, so placement caches keyed
  on it compute again.
- Placers lay the area again (`exclusions_changed`). Points an edit clears (by default plants and grass where the
  ground moved more than 5 cm or a mark is at least a half; a crater's ejecta take that mark at 5 cm too, so the soil and
  the missing blades end together; `clear` picks the kinds, 0 none) are a keep-out area for them
  through the exclusion registry, a grid shape per layer tile. The shape carries how far the
  soil is turned at each point and is read between the points over the band the soil is drawn in, so blades thin where
  soil shows (whole 1 m cells before, a stepped edge). Grass's far ring tiles over an edit are built again as its near
  tiles are (blades past the near radius stayed standing over the bowl before). The far voxel shell past the rings and
  the path tracer's grass stand-ins do the same: a column's suitability is multiplied by the share of its ground outside
  keep-out areas (up to 4 x 4 points a column, about one a metre), and only the tiles over the edit are built again.
- `WorldGround.albedo_at` (TerrainMaterial3D): its slope and the marks follow the layer (the material asks the
  landscape drawing its generator).
- The marks reach the terrain material through the stand map: disturbed soil as fresh turned soil (g and a: the rooting
  look, dark moist humus in clods, but over all of the ground and up the walls, where boar root in patches), scorch as
  soot (b; the white ash of a burn is burnt vegetation's, so none here). Terracettes, the erosion
  detail's gullies and the bank and cliff relief's slumps and ledges, the work of years, stay off turned soil (radial
  stripes in the bowl before; and a pale ring, a terracette: the material had put its steps' position through the
  chunk's transform twice, so on every chunk but the first it read the marks, and the soil's depth, somewhere else). Painted marks show within the stand map's
  256 m square round the camera, like trails and burns.
- `TerrainDeformer3D` takes a `Landscape3D` as its terrain (backend LANDSCAPE): its brushes write through
  `edit_heights` (SET) over the touched rectangle.

### Crater profile (real data)

`add_crater(position, radius, depth)` builds the edit from the surface burst crater of Glasstone and Dolan (1977,
"The Effects of Nuclear Weapons", 6.70 to 6.75; the shape scales with yield and the same ratios fit conventional
charges in dry soil): apparent radius Ra, apparent depth Da (dry soil Da/Ra = 0.5); a paraboloid bowl inside Ra
(volume 1/2 pi Ra^2 Da); the lip crest at 1.25 Ra, 0.25 Da over the ground; continuous ejecta to 2.15 Ra, thinning as
(Rc/R)^3.86 (their eq. 6.75.1). The lip rises from the bowl's wall slope to flat at the crest (a Hermite cubic, no
overshoot). Lip and ejecta come to about 1.1 times the bowl's volume, inside the bulking of broken soil (Glasstone:
about 30% for rock). The bowl and lip are marked disturbed, the bowl scorched. Conventional craters measured by
Ambrosini et al. (2002) for 100 to 500 kg of TNT 0.5 m above soil: 1.7 to 2.7 m across, D/H 2.2 to 2.7; a charge on
the ground D = 0.8 W^(1/3) m (Kinney and Graham 1985).
[Glasstone ch. 6](https://atomicarchive.com/resources/documents/effects/glasstone-dolan/chapter6.html),
[Ambrosini](https://www.famaf.unc.edu.ar/~torres/trabajosparapublicacion/23-simposio_homenaje_al_dr_carlos_prato/23-simposio_homenaje_prato-01.pdf)

### Budget

The issue's load: 20 craters of 5 to 10 m within one second on a mid-range phone, no frame over budget. A 10 m crater
with ejecta covers 22 m: at most 4 chunks of 64 m, so an edit is one queued rectangle, a few hundred points patched
and 4 to 9 chunks measured on the main thread; the meshes and collision are what the landscape already builds as it
streams. Edits landing in one frame merge into one application.

Measured (docs/bench/landscape_edits/edits_test.gd, cloud container, 5 cores, 1 m grid of 32-quad chunks): 20 craters
of 5 to 10 m one a frame took 5.4 ms in all, the worst frame 0.5 ms (4 chunks re-measured); all 20 in one frame
3.6 ms. Not yet measured on a phone; at a few times slower per core the worst frame stays a few milliseconds.

## Snow and water over edits (follow-up)

Under the connected-world rule an edit reaches every system that keeps its own copy of the ground. Each one already
re-reads the ground when it moves; what an edit needs is the same read over the edited rectangle, keeping the rest of
its state (a full refresh would throw away the pack's history, the pore water, the ruts).

### What shipped games do (latest first)

- Planet Coaster 2 (2024) re-runs its water over terraformed ground: a GPU shallow-water sim plus a CPU hydrostatic pipe
  model on 1 m cells, so a dug hole next to a pool fills.
- Timberborn (update 6, 2024; 1.0, 2025) keeps a per-cell water column over its voxel terrain: dynamite and digging
  lower the cells and water flows in on the next ticks.
- Cities: Skylines II (2023) runs water over the terrain and re-reads the heights under a terraform.
- None of them recomputes the whole map's hydrology on an edit: the local water model sees the new ground and the
  flow follows. Global depression filling (Priority-Flood, Barnes et al. 2014; Fill-Spill-Merge, Barnes et al. 2021)
  is O(N log N) over the whole map with no local update, so it stays a generator step.
- Snow on a battlefield: satellite and ground photographs of winter shelling (Debaltseve 2023, "black crater in the
  snow") show the snow gone from the bowl and buried under a dark ring of ejecta, white snow past it.
[Planet Coaster 2](https://gamedeveloper.com/programming/deep-dive-crafting-detailed-and-dynamic-water-in-planet-coaster-2), [Timberborn](https://godisageek.com/2024/10/timberborn-update-adds-new-physics-mod-support-and-more/),
[Fill-Spill-Merge](https://esurf.copernicus.org/articles/9/105/2021/), [snow craters](https://euromaidanpress.com/?p=387842)

### The rules

- Snow (`SnowCover3D`): on `WorldGround.ground_edited` the cells over the rectangle read their ground again (the
  ground query carries the edit layer). Where the ground moved, the pack went with the soil: thrown out of the bowl,
  or buried under the lip and ejecta (Glasstone's ejecta lands on the snow, it does not lift it), so those cells lose
  their snow, liquid water and layers; past the ejecta the pack stays. Sx (Winstral et al. 2002) is baked again from
  the new ground, so wind drift fills the bowl over the next storms, as drifted-in shell holes do. A threshold of
  1 mm of ground movement only keeps float noise out: Glasstone's ejecta already fades to nothing at 2.15 Ra.
- Snow surface (`SnowSurface3D`): the near snow mesh's ground lattice re-reads the rectangle.
- Weather (`WeatherMap3D`): the terrain wind's heights (MicroMet curvature and Sx, 8 m cells) and the orographic
  heights under its cells re-read the rectangle, so the lee and the snow line are measured on the edited ground.
- Ground (`GroundSurface3D`): its lattice re-reads the rectangle, keeping pore water, ruts, deposits and the beach
  table; rain then runs off into the bowl and stands there through the runoff it already models (shallow water,
  infiltration by the soil's conductivity, Rawls et al. 1982), so a crater in clay holds a pond, one in sand drains.
- Lakes and seas (`PhysXWaterSurface3D`): an edit under the simulated square measures the seabed again, as a terrain
  hole does (shore depth, swash, shore foam, contact wetness; the run-up slope keeps its 2 m bake). A crater dug below a
  lake's level next to it fills to the lake's level: a lake's shore holds the table at its level.
- Rivers (`PhysXRiver3D`): an edit over a river's bed builds it again. A river that measures its bed through a base
  height source (the uncarved ground) adds the edit layer to the ground the water sees, not to the channel it carves,
  so the gradually varied flow solve makes a pool over the bowl and a riffle over the lip; a river measuring by rays
  already meets the edited collision.
- Dune slacks (`TerrainGenerator3D.get_water_table_depth_at`): the table's depth is measured from the edited ground, so
  a crater in a slack reaches the summer table.

### Not covered

- No global re-route: a crater does not move a river's course or make a new lake from its basin; the generator's
  drainage stays as generated.
- Groundwater outside dune slacks and beach tables: the world has no water-table field, so a crater fills from rain
  and from a lake or sea beside it only. No data source for a world-wide table was found; documented, not invented.
- Measured (docs/bench/landscape_edits/follow_test.gd): a 4 m crater under 60 mm of snow on 1 m cells clears 256
  cells (bowl and lip bare, the pack 40 m off unchanged); a stream of 0.5 m3/s down a 0.27 slope over it pools 1.14 m
  deep, its surface 0.1 m over the downstream lip. Lakes' remeasure needs the GPU solver: not run headless.
- Dust thrown past the ejecta onto snow (light-absorbing impurity): no measured deposit for a blast; skipped.
