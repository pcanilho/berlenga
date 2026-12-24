# Editor tools for the world systems

Level designers set up the world systems through nodes and the inspector. Before this work the only tool in the
editor was the generator's Generate button. Everything else (Landscape3D, VegetationField3D, GrassField3D,
RockField3D, snow, weather, ground) skipped its work in the editor, so a level had to be built from a script, as
the landscape bench is. This note plans five tools, in build order. Each one follows an established editor
workflow, named below.

## What established tools do

- **Terrain3D** (Godot, MIT; never bundled, called by name only). `Terrain3DEditor` tools: Sculpt (raise, lower,
  flatten, expand, reduce, slope, smooth), Height, Texture, Color, Roughness (wetness), Angle, Scale, Autoshader,
  Holes, Navigation, Instancer (paints MultiMesh instances), Region. Operations: ADD, SUBTRACT, REPLACE, AVERAGE,
  GRADIENT. Brush data: image, size, strength, pen pressure, slope range, align to view, gamma, spin. Painting
  runs on the CPU. Bulk edits read a region's Image, edit it and push it with `update_maps`. Undo:
  `start_operation`, `backup_region` per touched region, `stop_operation` commits the edited regions as one undo
  step.
- **Unreal Landscape edit layers.** Sculpt and paint go into named layers that are composited over the base, so a
  layer can be hidden, reordered or cleared without losing the rest. TerrainDeformer3D already uses this model for
  brushes.
- **Unreal PCG editor mode** (UE 5.9, experimental). Tools: Draw Spline, Draw Spline Surface (fills a closed
  spline), Paint (raycast onto collision, adds points; Shift removes), Volume (drag a footprint, then a height).
  The tool adds a PCG component to the selected actor, or spawns a new one. Data layers choose what a paint
  stroke writes to. Generated content previews in the editor and is saved with the component.
- **Unreal PCG Biome Core.** Biome actors (volume, spline or texture), each with a Biome Definition: name, unique
  RGB colour and priority (lower wins). Each biome holds assets with generators and filters. A global pass merges
  overlapping biomes by priority. Hand-placed content is kept by exclusion volumes or closed splines tagged
  `BiomeExclusion`, and open splines tagged `BiomePath`. Generation can be partitioned into 256 m cells for World
  Partition.
- **Unreal foliage mode.** Paint, erase, single-instance place and reapply, against a list of foliage types.
  Instances are stored per level and per partition cell.

## A. Editor preview and bake

Reference: PCG's Generate and preview on the component; Terrain3D's live editor view.

Built:

- `TerrainGenerator3D.generate_on_ready` (on): a saved scene generates its ground when the node is ready, in the
  editor and in the game, unless a script generated it first (deferred a frame). `water_on_ready` (on) then builds
  the sea, lakes and rivers (`water_river_min_area`) as internal children that are never saved, rebuilt after the
  Generate button and after touch-ups. Generate no longer fails without a ground node: a Landscape3D reads the
  generator itself. Benches that generate in their own code set `generate_on_ready = false`.
- `Landscape3D.auto_rebuild` (on): rebuilds once its generator source has a result and each time it generates again
  (a script's own `rebuild()` first cancels the deferred one); a TerrainMaterial3D material is pointed at that
  generator (`use_generator`, new `get_generator`). Rebuild button.
  A source that is not a generator (a script with `sample_heights()`), or `height_image` alone, builds once as the scene
  starts and again at the source's own `generated` signal, if it has one (24 Dec). Checked by
  `docs/bench/landscape_edits/plain_source_test.gd`. In the editor such a script needs `@tool`; the node warns if not.
- `TerrainDataMap3D`: with `bake_on_ready` and a generator as height source, bakes once the generator has a result and
  again each time it generates, in the editor too. A queued bake is skipped when a script baked in the meantime.
- `editor_preview` (on) on VegetationField3D (Populate and Clear buttons), GrassField3D and RockField3D (Rebuild
  button): in the scene being edited they place as in the game round the editor's 3D view
  (`WorldContracts.get_view_camera`), without the game-time systems (trampling, fire, floods, rockfall, far bakes).
  Nothing they place is saved.
- Bench: `docs/bench/editor`. `make_world.gd` saves a scene of system nodes only; `check.gd` opens it in the headless
  editor and runs it, and checks ground, water, material, data map, plants, grass and stones appear with no script,
  and that saving keeps only the authored nodes.

Left for later: weather, snow and ground deformation previews (they need time stepping); a project world cache
folder so the cache ships with a level (`world/cache/path` already accepts one).

## B. Mask painter

Reference: Terrain3D's paint tools and undo by region; PCG's Paint tool with data layers.

Built (`modules/world/editor/world_mask_paint_plugin.cpp`): a "Paint Mask" toggle in the 3D toolbar for any selected
node with a mask slot: a Texture2D or Image property named `*_map` or `*_mask` with a matching `*_rect` property, or
on a node with `get_world_rect()` (the generator's `uplift_map` and `sea_map`). That covers
`VegetationField3D.density_mask` and `biome_map`, `GroundSurface3D.type_map` and `mud_map`, `WeatherMap3D.painted_map`
and `canopy_map`, and `TerrainSculptLayer3D.height_map`.

- Toolbar: slot, channel, operation (Add, Subtract, Replace, Smooth), Value, Radius (m), Strength, the texel of a new
  map, and Fill. Keys: see H below.
- The brush ray-marches to the generated ground (any TerrainGenerator3D in the scene), else a collider, else the
  node's height. A decal shows the painted channel.
- Undo: each stroke stores only the pixels it changed, before and after (Terrain3D's backup_region).
- A painted texture is updated in place, so nodes sharing it (biome fields) all see the paint; every node using it is
  told the changed rect through `notify_<slot>_changed(area)` when it has one. VegetationField3D re-places only the
  tiles there while streaming.
- Storage: a new map of a saved scene is saved next to it as `<scene>_<node>_<slot>.res` when the scene is saved.

Left for later: masks in 256 m tiles for open worlds (today one image per slot); pen pressure.

## C. Hand placement and keep-out areas

Reference: PCG Biome Core exclusions (`BiomeExclusion`, `BiomePath`); Unreal foliage single place.

Built:

- `WorldExclusion3D` (a Path3D): a closed curve is an area, an open one a track of `width`, no curve a box of `size`
  (rotation and scale apply); `fade` softens the edge; `kinds` flags Plants, Grass, Rocks. Moving or editing one
  announces the old and new bounds through `WorldContracts` signal `exclusions_changed(area)`.
  VegetationField3D (all three placement passes), GrassField3D (CPU tiles, the GPU fill falls back to the CPU in a
  touched tile; far rings) and RockField3D (coarse layers) keep out and place only that ground again.
- `PlacedPlant3D`: one variant of a PlantSpecies at the node's transform; draws it and keeps procedural plants (and
  stones, and grass with `clear_grass`) out of its footprint (`clearance`).

Left for later: an Instance paint tool that paints and erases placed plants in tiles; `PlacedRock3D`; ground detail
stones.

## D. Biome map

Reference: PCG Biome Core biome definitions and texture biomes.

Built: fields that share one painted `biome_map` (with `biome_map_rect`) each take a `biome_channel`. A field's
plants are kept by its channel's share there, normalised when the painted channels sum past 1, so overlapping paint
splits the ground; outside the map a field grows everywhere. Up to four biomes per map; paint them with B. A field
keeps its one Biome, so every existing rule and species order is unchanged.

Left for later: priority between biomes (PCG's lower-priority-wins) instead of shares.

## E. Freehand sculpt layer

Reference: Unreal Landscape edit layers; Terrain3D sculpt operations.

Built: `TerrainSculptLayer3D` (a TerrainBrush3D) under the generator holds a painted map of offsets in metres
(`height_map`, `height_map_rect`, `height_scale`), painted with B: Add raises by Value metres, Subtract lowers,
Replace eases to Value, Smooth smooths. The generator adds its offsets at the grid's nodes in the touch-ups, so lakes
and rivers re-solve round sculpted ground, and adds the strokes finer than its cells when it draws the ground (each
layer's offset less the nodes' interpolated sum). Layers stack in tree order; turning one off restores the ground.

## Rules for all five

- No visual change in the game: tools only change what a designer authors. Each tool gets a bench check, and a
  raster and path-traced pair of a painted or placed result at 100% crop.
- Editor work runs on worker threads within the same budgets as in the game.
- Each tool gets a site line when it lands.

## Preview speed (29 Nov)

Bench: `docs/bench/editor/iterate.gd` builds the systems as in a level (generator, Landscape3D, data map, plants
streaming round the view, grass, stones) and times each edit until every system has settled, with the longest single
frame (the freeze a designer feels). Cloud, 4 cores, headless.

| edit | 1 km, 16 m cells | 56 km, 128 m cells (area passes off) |
| --- | --- | --- |
| open the level | 20 s (6 s worst frame) | 159 s (124 s frame) |
| density mask set / paint stroke | 0.7 s / 0.1 s | 17 ms / 31 ms |
| keep-out box added / moved | 0.5 s / 0.08 s | 0.5 s / 0.08 s |
| sculpt stroke (3 m bump, 8 m wide) | 10.7 s (8.9 s frame) | 78 s (31 s frame; touch-up pass 21 s) |
| generator setting, Generate | 3 s | 181 s (125 s frame) |

Painting and keep-out areas are already incremental (tiles in the changed rect). The ground is not: a touch-up
re-solves the whole world's water, re-bakes the whole data map and rebuilds every Landscape3D chunk, and Landscape3D
first waits for its previous rebuild's cliff surfaces to finish (`_on_source_changing`), which is the 9 s freeze at
1 km. With the area passes on (sky, detail filter, droplet erosion) the 56 km Generate takes 3 to over 7 minutes
(steep-ranges.md).

Fixed on the way: a sculpt stroke could crash while stones were being placed on workers (RockField3D now stops its
placement jobs on the generator's `changing`, as Landscape3D does).

How other tools keep it fast:

- Unreal PCG generation modes: "Generation modes split the generation domain of a PCG Component into a grid, with
  each cell containing its own local PCG component"; hierarchical grid sizes per node; "Treat Editor Viewport as
  Generation Source" generates round the editor camera; editor work is budgeted (`pcg.EditorFrameTime`, 50 ms a
  frame). (dev.epicgames.com, using-pcg-generation-modes-in-unreal-engine)
- Unreal Landscape edit layers: a brush stroke merges only the components it touches (edit layers docs).
- Ghost Recon Wildlands (80.lv): terraforming ran on the render farm, "within a few minutes they would have the
  result ready to stamp on the terrain"; settlement cooking was cached to disk and computed "in smaller clusters at a
  time"; the instancer allowed "final tweaks to the town without having to re-cook it completely".
- Horizon Zero Dawn (Guerrilla, GDC 2017): placement is evaluated on the GPU at run time, so the editor shows the same
  result with no bake step.

### Step 1: patch-only touch-ups (29 Nov)

Plan picked: patch-only touch-ups, then no freezes, quick-look Generate, cached stages. Step 1 done; same bench:

| edit | 1 km before | 1 km after | 56 km before | 56 km after |
| --- | --- | --- | --- | --- |
| sculpt stroke, settled (includes the 0.4 s brush debounce) | 10.7 s | 0.75 s | 247 s | 1.2 s |
| sculpt stroke, worst frame | 8.9 s | 0.29 s | 51 s | 0.68 s |
| open the level | 20 s | 15 s | 221 s | 211 s |
| Generate | 3 s | 3 s | 442 s | 265 s |

The 56 km columns are the unchanged engine and this one run back to back on the same machine (it ran slower than the
first table's day: 78 s then for the stroke). Generate is faster because a full Generate no longer waits for the
last cliff meshes either.

What changed:

- Areas, not the world. A brush or sculpt stroke reports the ground it can reach
  (`TerrainGenerator3D.touch_up_changed(area)`, `TerrainSculptLayer3D.notify_height_map_changed(area)`); the
  touch-up grows it to the cells where rivers or lakes moved (`get_last_touch_up_rect`). With the water unchanged:
  water bodies are not re-solved, only the spray of falls reaching the area is splatted again (the falls are kept from
  the last full pass; that was 25 s at 56 km), and the falls' lips are kept when no river runs through the area.
- Landscape3D refreshes only the chunks in the area (`_refresh_area`: the 4 m points and chunk errors in parallel,
  fine chunks read again) instead of a full rebuild, and redraws only the area of the relief and cliff maps (checked
  texel for texel against a full redraw: 0 differing). 0.6 s to 36 ms at 1 km.
- No waiting on stale work. Landscape mesh batches are dropped on a change: jobs not started return at once and cliff
  builds under way stop at their next check (a cancel waited 250 ms behind them, now under 15 ms; also on a full
  Generate). RockField3D placement jobs still queued are marked dropped and freed once they run (`detail_orphans`,
  `coarse_orphans`) instead of being waited for behind other low-priority work (4 s at 1 km); running ones stop early.
- The stones' cache key read every landscape height after each edit (7 s at 56 km): a streamed Landscape3D now
  stands for its heights with its generator's result hash, which also gained the sculpt layers' painted maps (they
  were missing from `hash_result`).
- TerrainDataMap3D reads a generator's heights and geology directly and on workers (was a script call per texel):
  250 ms to 85 ms.
- Fixed on the way: `channel_area` after touch-ups could be left from an earlier pass (now restored from the generated
  state when the water is unchanged).

Left for step 2 (no freezes): the data map's bake (85 ms), the sky pass at small sizes (45 ms) and the lips pass when
a river crosses the stroke (185 ms at 56 km) still run on the main thread.

### Step 2: no freezes on a stroke (29 Nov)

- TerrainDataMap3D bakes on worker threads (`is_bake_pending`): the old maps stay bound until the new ones are applied
  in one step; a touch-up re-reads only its area (checked against a full bake: 0 of 12 channels differ).
- The lips pass keeps the lips of rivers the touch-up did not move (185 ms to 7 ms at 56 km).

Same bench, sculpt stroke: worst frame 0.29 s to 0.24 s at 1 km, 0.68 s to 0.28 s at 56 km. Settling takes a few
frames longer (1.6 to 1.8 s at 56 km) because the data map now arrives after the ground. Left on the main thread: the
sky pass at small sizes (60 ms) and the relief maps (40 ms) at 1 km.

### Step 3: quick-look Generate (30 Nov)

| 56 km world | before (step 2) | after |
| --- | --- | --- |
| open the level: first look | 252 s | 54 s |
| open the level: longest freeze | 197 s | 33 s |
| Generate: first look | 384 s | 77 s |
| Generate: longest freeze | 199 s | 59 s |

Same machine and day, back to back. The full 4 m detail then fills in behind on workers (about 7 more minutes at 56
km, the editor responsive meanwhile; the next open reads it from the world cache). Worlds whose heights fit the pool
(1 km) are not paged and build as before.

What changed:

- `Landscape3D.quick_look` (default: in the editor). On a paged world rebuild() fills each 256-point block of the 4 m
  grid from every 8th point, bilinear between (cached blocks in full), and shows the ground. Blocks are then read in
  full on workers, nearest the camera first, with all workers but one while the view reads nothing of its own; each
  block's chunks are measured and redrawn as it lands. The estimate of what the 4 m grid misses (a sparse set of
  chunks read in full) also runs on workers (11 s off the main thread at 56 km). A running game keeps the old full
  first frame unless set to Always. Checked: after the fill the drawn ground on the 4 m points equals the generator's
  (400 random points, `iterate.gd --pool=1` pages a 1 km world); terrain_gen checks 136 of 136.
- Contact-spring falls are traced in parallel (each walks its face down; serial before).
- Generate with brushes or sculpt layers bakes the spray and the sky once, in the touch-up pass that follows
  (both were baked twice; nothing reads them in between).

Left for step 4 (cached stages): the generator itself (33 s at open, 59 s on Generate at 56 km: stream power, rivers,
the falls) and 14 s of Landscape3D setup (chunk errors and the tile tree) on the main thread.

### Step 4: cached generator stages (30 Nov)

`TerrainGenerator3D.cache_stages` (default on) keeps the two slowest stages in the world cache:

- The erosion run (stream power, strata and the ice ages between). Keyed by every stored property and the grids the
  run reads (uplift, outlets, inflows). It stores the state just before the fine grid's last step (heights, fill, the
  drainage area and receivers the rock layers read, the ice's warm start), and that last step runs again from it, so
  the solver's buffers come out exactly as a full run leaves them.
- The falls the spray map is baked from (each traced down its face). Keyed by the properties and the result hash.

| 56 km world, opened a second time | before | after |
| --- | --- | --- |
| the generator | 32 s | 3 s |
| everything settled, full detail | 471 s | 20 s (the ground's blocks come from the world cache too) |
| 8 km world, Generate after setting a property back | 86 s | 29 s |

Checked: the cached result equals a full run (heights, falls, spray, geology and rivers compared, with strata and
ice ages on and off: `terrain_gen --test`, 143 of 143, two new checks). Only identical settings hit (the key holds
every property), so this serves reopening a level, undoing a change and stepping back through tries; a property
the run does not read still misses.

Fixed on the way: Generate read the last run's late layers (droplet tiles, dunes, sand sea, lobes, touch-ups) while
its early stages sampled the ground, so a Generate could differ from opening the same settings anew (the falls and
springs moved). Each Generate now starts from a clean result, and the springs are read from the final ground (also
after touch-ups).

Left: Landscape3D's setup on a paged world (12 to 14 s at 56 km: chunk errors and the tile tree on the main thread).

### Step 5: the ground's setup off the main thread (30 Nov)

Of the 14 s Landscape3D spent setting up a 56 km paged world, 7 s was the tile tree's own gaps and 4 s the chunk
errors, both on workers already but with the main thread waiting.

- With the quick look, the tile gaps are measured on workers after the first frame, each tile once its 4 m pieces are
  read in full (`tiles_pending` in the stats). Until then only its chunks' errors count, as while the rough ground is
  drawn. This also fixes tiles keeping gaps measured on the rough ground for good.
- Chunk errors read precomputed taps (per level: each point a triangle covers, its corners and weights), the same
  floats as before, so the same errors bit for bit.

| 56 km world | before | after |
| --- | --- | --- |
| ground setup at open | 14.2 s | 4.7 s (3.2 s of it the rough 4 m grid the first frame shows) |
| reopen: longest frame | 14.8 s | 4.5 s |
| reopen: everything settled | 20 s | 10 s |

Checked: the tiles drawn from a high view equal a tree measured in full, after open and after Generate (iterate.gd,
1 km paged and 56 km); drawn triangles from six views equal the old chunk error code's, paged and not;
`terrain_gen --test` 143 of 143; tools_test passes.

### Progress, never a silent freeze (30 Nov)

Some steps still hold the editor's main thread: Generate (the generator's stages run in the call) and the ground's
first build after it. Paulo: a freeze may be unavoidable, a silent one is not.

How editors do it:

- Godot: `EditorProgress` (editor/editor_node.h) opens the modal progress dialog; each `step()` sets the stage text and
  bar and runs `Main::iteration()` so the dialog draws (at most every 0.2 s unless forced,
  editor/gui/progress_dialog.cpp). The dialog blocks input and stops the other windows' processing. Work on threads
  uses `EditorProgressBG`, a bar in the status bar.
- Unreal: `FScopedSlowTask` with `EnterProgressFrame(work, text)`; `MakeDialogDelayed(seconds)` shows the dialog only
  once the task has run that long, so short steps never flash a dialog
  (https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/Misc/FScopedSlowTask). Nested tasks
  fold into their parent's bar.
- Unity: `EditorUtility.DisplayProgressBar(title, info, progress)` for a blocking step (cleared with
  `ClearProgressBar`), and the `Progress` API (`Progress.Start/Report/Finish`) for background tasks shown in the
  status bar and the Background Tasks window
  (https://docs.unity3d.com/ScriptReference/EditorUtility.DisplayProgressBar.html,
  https://docs.unity3d.com/ScriptReference/Progress.html).

What the world does (`WorldProgress`, modules/terrain_deform/world_progress.h): Godot's dialog, Unreal's delay and
nesting.

- A step that holds the main thread steps it at each stage. After half a second the dialog shows the step's name,
  the stage and a bar: Generate stage by stage (the erosion run step by step, level by level), then the ground's
  build (reading the heights, measuring, tiles, the first view). Shorter steps show nothing.
- While the dialog draws, the edited scene does not process, so nothing reads a world half made; an auto Generate or
  ground build that comes due meanwhile waits for the next frame. Both now start on the next frame rather than in a
  deferred call, where Godot's dialog cannot open.
- The ground still coming in at full detail after the freeze shows in the status bar ("Ground detail", pieces read).

Checked in the editor itself (a virtual display, 56 km world, Generate pressed), which found four things, all fixed:
the bar sat at 5% through erosion (now weighted by time: erosion fills 5 to 55%, the waterfall spray 82 to 92%); reading the heights showed no
movement (now counts its pieces); Godot's dialogs opened with a full bar before the first step; and Godot 4 never
puts its background tasks (`EditorProgressBG`) on screen, so they now sit in the bottom bar before the version. It
also showed that in the editor a huge world's full-detail ground never came in: each finished batch of 4 m pieces
waited for a moment with no mesh batch running, and in the editor's view a new one starts every frame. A finished
batch now waits at most four frames.

### Finding silent freezes (13 Dec)

The rule above only holds where someone thought to step a progress bar. To find the stalls nobody stepped, the editor
watches itself, as other engines do:

- Unreal: `FThreadHeartBeat` (Runtime/Core/HAL/ThreadHeartBeat.h) runs a thread that the game and render threads
  heart-beat each frame; a thread silent past the hang threshold is reported with its callstack. `FStallDetector` does
  the same for scoped regions with a budget
  (https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/FThreadHeartBeat).
- Unity: the editor opens its own "Hold on... busy" bar when the main thread stops answering for a while, whatever
  caused it (https://discussions.unity.com/t/lots-of-busy-hold-on-etc/777806).

The watch (`WorldProgress::start_freeze_watch`, on with `BERLENGA_FREEZE_WATCH`): each editor frame is a heartbeat; a
gap over half a second during which no progress dialog showed is a silent freeze and prints "Silent editor freeze".
The time the RenderingServer spends drawing is left out (between `frame_pre_draw` and `frame_post_draw`), so a slow
software renderer in the cloud does not count; that is GPU cost, not the editor's code. With a file path instead of
`1`, a watchdog thread signals the main thread every 50 ms through the stall and records its stack (`backtrace`)
there; `addr2line -C -f -i -e <editor binary> <offsets>` names the code.

The sweep: `BERLENGA_FREEZE_WATCH=<log> bash shots.sh freezes 0 0 0 300 -0.6 0.5 --dress=0 --water=0
[--world_size=4096]` on world.tscn makes each edit in turn (generator seed and size, density mask stroke, sculpt
stroke, drawn river points, keep-out, populate, data map bake and resolution, grass and rocks rebuild and properties,
a weather node, a species edit, World Map, undo).

Found and fixed:

- A plant field placing itself again after a terrain edit (1.6 s on the 1 km bench in the cloud, more on bigger
  worlds): it ran in a deferred call, where the progress dialog cannot open, as one call. It now runs on the next frame
  (`WorldProgress::call_soon`) and places in tenth-of-a-second slices (`_place_run`, the streaming tiles' slicing),
  stepping the dialog species by species.

## Round 2 (30 Nov): drawn rivers, outline fill, drag preview

Paulo picked three tools from two references: terrain3d_scatter (Leandro Bernal, MIT; approaches only, no code, Terrain3D
never bundled) and Canvas of Kings (paths and plots that fill themselves). In order:

### F. Drawn river (`TerrainRiver3D`)

A Path3D under the generator, drawn spring to mouth, that cuts its channel as a touch-up and carries water. What it
builds on:

- **The bed: breaching, not filling.** Hydrological DEM conditioning either fills the pits a drawn stream crosses or
  cuts through the barriers; cutting ("breaching") keeps the most ground as it was (Lindsay 2016, "The practice of DEM
  stream burning and breaching", Hydrological Processes 30). Down the path the bed is the running minimum of the ground
  less the channel depth, never rising, with a least fall per metre so it always drains (the epsilon of Barnes et al.
  2014's Priority-Flood, which the touch-up already routes with). A ridge across the path is cut through; a hollow is
  crossed at the bed.
- **Reach types by slope.** Montgomery and Buffington (1997, "Channel-reach morphology in mountain drainage basins",
  GSA Bulletin 109) sort reaches by gradient: pool-riffle and plane-bed on gentle slopes, step-pool on steep ones
  (a few per cent and up), cascades steeper still; Rosgen (1994, Catena 22) uses the same breaks. On a steep run the
  bed holds level and drops in steps: a step where the ground has fallen `fall_height` below the held bed is a fall,
  with a plunge pool under it (pools grow with the drop and the flow: Scheingross and Lamb 2016, JGR Earth Surface,
  model their self-adjusting depth; here a fraction of the drop, set by `pool_depth`).
  Each fall is a face at its lip: the bed holds the upper run's height along the course segment into the step and
  drops over its last 0.4 m, so the full-resolution ground (and a river reading it) has a real step and pool, not a
  ramp over one course spacing.
- **Cross-section.** The generator's own channel shape: a parabolic bed within the half width and banks easing back to
  the ground over a half width more (its meandered channels, Leopold and Maddock 1953 hydraulic geometry for the width
  when the discharge sets it). The drawn river is one more of those channels, so the ground reads it at full
  resolution, finer than the grid, and the grid under it is lowered too so the water routes along it.
- **Water.** The touch-up re-solves the lakes and routing round it as for any brush; the auto water adds a river along
  the drawn path (PhysXRiver3D with PhysX, which finds its own falls on the steps; a plain path without), at about 0.6
  of the bank depth over the bed (the generator's ordinary-flow stage).

- **How engines draw them.** Unreal's Water Body River is the closest: an open spline with per-point River Width,
  Depth and Velocity that carves the landscape through an edit-layer brush, a channel profile curve (an S-curve by
  default) times the point's depth, a falloff by width or angle, and a Min blend where a river meets a lake (Epic,
  "Water Body Actors"). Same shape here: a profile easing to the banks, the cut only lowering (Min), per-point width
  and depth a later step (the path's own point data). Houdini has no path carve of its own (channels are remaps or
  cutouts by geometry). Paris, Guérin, Collon and Galin (SIGGRAPH Asia 2023, "Authoring and Simulating Meandering
  Rivers") evolve a drawn river network with a migration law under user trajectory constraints, at interactive
  rates: the natural next step for a drawn river that should meander on its own (the generator already meanders its
  rivers, Leopold and Wolman's wavelengths), kept for later.

### G. Outline fill (twin of WorldExclusion3D)

Canvas of Kings fills a drawn plot with a forest in one step and keeps it editable. Here: a closed outline that grows a
chosen biome or stand inside it, the opposite of a keep-out, read by the plants, grass and stones like exclusions are.
Placement stays the fields' own (Poisson-disk spacing, Bridson 2007, and their species rules).

### H. Drag preview and brush keys

terrain3d_scatter places at low density while a volume is dragged and at full density on release. The same here for
strokes, keep-outs and outline fills, so a drag never waits on a full placement. Keys while painting: Ctrl reverses
(raise and lower, paint and erase), Shift smooths, Alt+click picks the height or value under the cursor, [ and ] size
the brush, Esc or right-click drops the stroke.

Built (30 Nov):
- `VegetationField3D` notes each mask change and keep-out or fill change. Two within 0.4 s make a burst. While it
  lasts, streamed tiles are placed at a quarter of each species' density: the lowest ranks, which the full pass keeps too, so
  release mostly adds plants rather than moving them. After 0.4 s with no edit, the thinned tiles are placed again
  in full (the old tile shows until its replacement lands). A field that does not stream is populated once, when the
  burst ends. Editor only; a game places in full.
- The paint tool hands the stroke to a slot's node live, at most ten times a second, when that node refreshes part of
  itself (`notify_<slot>_changed`: the density mask and biome map). Other slots (the generator's maps, the sculpt
  layer) still apply on release, as each store rebuilds the world. The stroke's undo step is still made on release.
- Grass and rocks are still placed in full during a drag.

## Round 3 (1 Dec): showcase setups in the editor (plan)

Paulo (1 Dec): the engine should recreate showcase shots such as the bamboo meadow, and close the engine gaps they
expose. Vegetation is turning three things into engine features: the bamboo meadow as one ready-made setup, a mixed,
clumped ground-species mix built from measured data, and the sun placed behind cloud with the grade. This plan covers
the editor side of each. The node and resource names below are proposals until vegetation fixes the APIs (asked
through the coordinator); the tools only call those APIs and never keep their own copy of a setup's rules.

How others do it:
- **Setups as assets dropped on the ground.** Unreal's PCG framework (5.2 and later) runs a graph asset inside a
  volume or along a spline; the Electric Dreams demo's biomes are data assets (which species, which rules) assigned
  to volumes and splines, with painted overrides (Epic, "Procedural Content Generation Overview", and the Electric
  Dreams environment talk, GDC 2023). Its older Procedural Foliage Spawner seeds Foliage Type assets inside a volume.
  Horizon Zero Dawn places from authored ecotopes read through painted density maps (Guerrilla, "GPU-Based
  Procedural Placement in Horizon Zero Dawn", GDC 2017). Far Cry 5 paints biomes with splines and masks over a
  procedural base (Ubisoft, "Procedural World Generation of Far Cry 5", GDC 2018). SideFX Labs ships biome tools that
  fill a curve with a biome definition.
- **Species mixes painted as one layer.** Unreal's Landscape Grass Type ties a list of grass meshes with densities
  to one painted layer, and Unity's terrain paints detail prototypes. In both, the painter paints the community, not
  each species, and the asset holds the shares.
- **Placing the sun by pointing.** Unreal moves the sun's directional light by dragging in the viewport with Ctrl+L.
  Blender's Sun Position add-on points the sun at a spot clicked on an HDRI ("Sync Sun to Texture"). Both put the
  sun where the eye wants it, not by typing angles.

### I. Place a setup (the bamboo meadow and the next ones)

- Built 2 Dec (`modules/world/editor/world_setup_plugin.cpp`): "Place Setup" in the 3D toolbar of a selected
  `VegetationField3D` lists the setups (Bamboo Meadow). Choosing one builds it once a session under a progress dialog
  shown at once (`WorldProgress.show_now`; the bamboo meadow takes about 20 s in the cloud), then
  `VegetationSetup.apply` gives the field its species and mix and sets the shared systems' settings; one undo calls
  `VegetationSetup.restore`. Settings with no node in the scene show a warning naming the missing classes. Shot:
  `SCENE=mix.tscn bash shots.sh setup ...`. Then a click on the ground drops it inside a 40 m `WorldFill3D` box
  there (the field grows only inside; its curve reshapes it; Esc or right-click cancels), one undo with the setup.
  Anchor discs (`PlantSpecies.patch_anchors`) draw on the ground for a selected field, with a centre handle to move
  and a rim handle to size; a disc shared by several species (grove and edge) moves for all; one undo per drag.
- Plan:
- A setup is a resource (proposed `VegetationSetup`): its species, their mix, its patch anchors, and the wind, mist
  and leaf settings it expects from the shared systems. Vegetation owns it and its `apply`.
- Editor: a "Place Setup" menu in the 3D toolbar of a selected `VegetationField3D` lists the setups. Clicking the
  ground drops an outline (a `WorldFill3D` of the setup's default size) with the setup applied to the field inside
  it. The outline's handles reshape it, and the drag preview (H) keeps the edit live.
- The setup's anchors (the bamboo grove's patch discs, `PlantSpecies.patch_anchors`) show as discs on the ground
  that can be moved and resized; each move touches only the tiles under the old and new disc.
- Shared systems are set, never copied: placing the bamboo meadow sets the wind's `eddy_size`, LeafFall3D's
  `wind_shed` and the mist through their own nodes, and an undo puts them back. When a system is missing (no
  LeafFall3D on the field), the inspector's warning says so and offers to add it.
- Progress: applying a setup builds meshes (bamboo variants, leaf meshes). Anything past 0.5 s runs under
  `WorldProgress` with its stages named (species meshes, placement, far shell), and the meshes are built on workers
  where they can be.

### J. Paint a species mix

- Built 2 Dec (`modules/world/editor/world_mix_plugin.cpp`): a field whose biome has a mix (`Biome.mix`) shows
  "Species mix" at the top of its inspector: each species with its frequency as a slider, "target, placed" from
  `SpeciesMix.get_placed_frequencies` (refreshed twice a second), and its source under it. A drag re-places as it
  moves (the field's edit burst) and is one undo step. Shot: `SCENE=mix.tscn bash shots.sh mix ...`. Where the mix
  grows is painted with Paint Mask (B) as before; Alt+click "pick mix" across fields is left for later, as Paint Mask
  already uses Alt+click to pick a value.
- Plan:
- The mix is one paintable layer: the existing density mask or biome map channel selects where the mix grows, and
  the mix (proposed `SpeciesMix`: species, measured shares, clump size and cover per species, the source of the
  measurement) decides what grows there. Painting never edits per-species maps.
- Inspector: each species' target share beside its placed share, counted over the field's streamed tiles (or the
  view). A share slider changes the target, and only tiles in view are placed again (the drag preview).
- A "Pick mix" brush key (Alt+click, as H) reads which mix is under the cursor; the brush then paints that mix.
- Measured data stays visible: the mix's source (the paper or survey, its plot size) shows in the inspector, so a
  changed share reads as a departure from the measurement.

### K. Sun behind cloud, and the grade

- "Point Sun" (built 1 Dec, `modules/world/editor/world_sun_plugin.cpp`): a toggle in the 3D toolbar when a
  `DirectionalLight3D` or a `WeatherMap3D` is selected. With it on, a left drag in the view aims the sun (the selected
  light, else the weather map's `sun_light`, else the scene's first directional light) at the point under the
  cursor, kept at or above the horizon; the toolbar reads its heading and elevation. Holding Shift asks the cloud deck
  (`WeatherMap3D.find_sun_behind_cloud`, from the clouds thread) for the thickest cloud within 12 degrees of heading
  and 8 of elevation and puts the sun there, which is what the bamboo shot does in code. Right click drops the drag;
  a whole drag is one undo. Shot: `SCENE=sun.tscn bash shots.sh sun ...` (a bare plane, no generated world).
- The grade travels with the shot as a camera or environment preset (vegetation's grade feature); the editor only
  picks and applies it, with an A/B toggle in the toolbar.
- Path tracing must not remove detail: the toolbar's A/B shows raster and path traced at the same view.

### Order and checks

1. K first: it needs only the sun and cloud APIs, and it helps every showcase shot.
2. I, once vegetation's setup resource lands (bamboo meadow first).
3. J, once the mix resource lands.

Each gets a `tools_test.gd` check (the setup's species grow inside its outline only; a mix's placed shares match its
targets within a tolerance; the sun ends behind the cloud the tool picked) and an editor shot for the site.

- I, the setup resource, built 2 Dec (vegetation, `modules/vegetation/vegetation_setup.cpp`): `VegetationSetup`
  with `species`, `mix` (SpeciesMix), `settings` ("Class:property" -> value, set on that system's first node in the
  field's scene) and `source`; `apply(field)` returns `{biome, settings, missing}` and `VegetationSetup.restore(field,
  previous)` undoes it; `VegetationSetup.make_bamboo_meadow(variants, textures, season)` is the bamboo meadow (groves
  at 45%, their shrub mantle, the A1 survey mix cut to 0.5 m, blade width 0.015, LeafFall3D wind_shed 80).

## Round 4 (3 Dec): shot list and top-down map

Two ideas from the Veld note (`veld.md`, ideas 2 and 3), picked by Paulo.

### Research

- **Sequencers render named shots by command line.** Unreal's Sequencer keeps each shot as a sequence whose Camera
  Cut track picks the camera
  ([camera cut track](https://dev.epicgames.com/documentation/en-us/unreal-engine/cinematic-camera-cut-track-in-unreal-engine));
  Movie Render Queue renders a sequence from the command line with fixed timing and warm-up frames for temporal
  effects ([command line rendering](https://dev.epicgames.com/documentation/unreal-engine/using-command-line-rendering-with-move-render-queue-in-unreal-engine)).
  Unity's Timeline drives cameras and the Recorder captures them at a fixed frame rate
  ([Recorder concepts](https://docs.unity3d.com/Packages/com.unity.recorder@5.1/manual/concepts-and-features.html)).
  Godot already has both halves: an `AnimationPlayer` track on a `Camera3D`, and Movie Maker (`--write-movie`,
  `--fixed-fps`), which runs the game at a fixed step whatever the render costs and quits with the scene
  ([Creating movies](https://docs.godotengine.org/en/stable/tutorials/animation/creating_movies.html)). What is
  missing is the naming, the editor buttons and the warm-up: path tracing and TAA need frames before the first kept
  one (as MRQ's warm-up), so the shot waits for `is_pathtracing_ready` and settles before it plays.
- **Large-world editors give a 2D map beside the 3D view.** Unreal's World Partition editor is a 2D grid of the
  whole world over a baked minimap, used to load regions and jump the view
  ([World Partition](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine),
  `SWorldPartitionEditorGrid2D`). Gaea's viewport switches to a 2D view with its data maps (flow, erosion, masks) as
  overlays ([Gaea viewport](https://docs.quadspinner.com/Guide/Interface/Viewport.html)); World Machine and Veld do
  the same. Painting a mask in 2D over a 44 km world is faster than in perspective, where far ground is foreshortened.

### Shot list

- `ShotList` node: an `AnimationPlayer` (its "shots" library: one animation per shot, a still is one key) driving a
  `Camera3D`, with `fps`, `resolution`, `warmup_frames` and `spp`. Run with `-- --shot=NAME` (and `--pt` for path
  traced), it makes the camera current, waits for the path tracer, warms up, plays the shot and quits.
- Editor: selecting the node gives "Add Shot" (the editor view as a new shot), "Add Key" (the view as the next key of
  the chosen shot), "View" (the editor camera to the shot's start) and "Render" / "Render PT pair", which run Movie
  Maker in a separate process into `shots/NAME/raster` and `shots/NAME/pt`, the warm-up frames removed. Progress in
  the status bar; no freeze.

### Map

- "World Map" bottom panel beside the 3D view, so the Paint Mask toolbar stays in reach. It draws the generator's
  grid as layers: relief (hillshade), rivers and drainage, geology, sediment, water, biome maps, and the map being
  painted, live. Pan with the middle button, zoom with the wheel, double-click moves the 3D view there; the 3D
  camera shows as a marker.
- With Paint Mask on, strokes on the map paint the same slot through the same code (one undo per stroke, Ctrl
  reverses, Shift smooths, Alt picks, Esc or right-click cancels).
- Layers are built once per generate, under `WorldProgress` when slow.
