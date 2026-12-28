# Vegetation: cheaper plants and streamed placement

Two performance steps for VegetationField3D and PlantGenerator, so that dense woods and meadows
scale from a bench map to an open world. Both have to keep the look: no visible pop, and no
detail lost under path tracing.

## 1. Cheaper plants

### Where we are

PlantGenerator builds distance LODs with meshoptimizer (`ImporterMesh.generate_lods`, as the
scene importer does). Measured per surface (triangles at LOD 0, then the smallest LOD reached):

| Preset | Stems and blades | Leaf cards / leaves |
| --- | --- | --- |
| Bramble | 19,796 to 168 | 6,560 to 20 |
| Heather | 6,200 to 1,048 | 4,160 to 1,040 |
| Woodruff | 4,816 to 270 | 1,088 to 272 |
| Bracken | 9,896 to 170 | 1,720 to 10 |
| Ivy | 2,576 to 390 | 2,800 to 140 |

Edge-collapse simplification works on connected stems but stalls at about a quarter on surfaces
made of many separate small leaves and cards: each card is its own island with a border, and
meshoptimizer keeps borders. Heather and woodruff are exactly that, so a heath of them stays at
thousands of triangles a plant at any distance.

### What others do

- **SpeedTree** (used by UE, HDRP, CryEngine titles): LODs *reduce leaf count* and scale the
  surviving leaves up so the crown keeps its silhouette and coverage, then a billboard last.
- **Unreal Engine 5 Nanite foliage**: "Preserve Area" grows the remaining triangles as a
  cluster simplifies, for the same reason: thin and separate parts otherwise vanish or lose
  coverage at a distance.
- **CryEngine** (Kingdom Come: Deliverance 2): vegetation LODs with dissolve between them and
  sprites far away; grass as merged instanced meshes.
- **Frostbite** (Battlefield): leaf cards fade out by distance; far trees as impostors.
- **Horizon Zero Dawn** (van Muijden, GDC 2017): per-asset LODs with dithered transitions.
- **Octahedral impostors** (Brucks, Fortnite, 2018): a plant baked into views on an atlas,
  drawn as one quad from any angle. Right for shrubs over about a metre at mid distance.
- **Unity HDRP**: LODGroup with dithered crossfade; leaves the reduction itself to the asset.

### Plan

1. **Leaf and card reduction with area kept.** PlantGenerator gives every leaf and card a
   stable rank (stored per vertex, beside the organ pivot it already keeps in UV2.y for
   bending). Its LOD chain drops cards by rank, highest first, for leaf and card surfaces
   (index lists only, so no extra vertex memory); stems keep meshoptimizer LODs. The plant
   shader shrinks a card to its pivot as the camera nears the distance where its LOD drops it,
   and grows the survivors to keep the covered area (SpeedTree, Nanite Preserve Area). The
   card is gone before the index list loses it, so there is no pop. This is the same rank
   and grow scheme the far-distance stage uses for whole plants.
2. **Impostors for the larger shrubs** (bramble, bracken, broom, heather clumps): octahedral
   impostors baked by PlantGenerator, drawn in raster beyond a set distance with a dithered
   crossfade. The path tracer keeps the smallest mesh LOD (a flat impostor would lose depth
   and shadows under path tracing, against the rule that path tracing must not remove detail).
   **Built (1a).** Leaf surfaces with 24 or more cards (petals excluded: dropping them dims
   the flowers) keep the pivot and a Weyl-sequence rank per card in CUSTOM0; each LOD level
   keeps the cards ranked under its share and then lets meshoptimizer simplify the survivors
   within the same error, so cards and their outlines both shrink. Triangles drawn by a
   2,600-plant heath bench (raster, 640 x 360 view across it): heather 112k to 70k, woodruff
   42k to 17k, bramble unchanged (its leaves were already reduced by meshoptimizer). Raster
   crops match; path traced frames before and after differ by 0.15 of 255 on average (the
   path tracer draws the full mesh and the shader keeps every card at full size up close).
   **Built (1b).** `PlantGenerator.make_impostor()` bakes on the CPU (all cores, about 0.1 s a
   plant): 8 x 8 hemi-octahedral views with frame directions at the cell centres (the lowest
   ring looks about 7 degrees down, so flat leaves do not vanish edge-on), each 64 texels fitted
   to the plant's extent from that side, 4 x 4 samples a texel. Atlas A: albedo (as the plant
   shader colours it, wear included) and coverage, raised by half so leaves under a texel still
   pass the alpha test, with mips that keep the share passing (Castaño 2010). Atlas B: normal
   (octahedral), depth, back light. The shader blends the three nearest views (Brucks),
   reprojects each through the view ray, writes depth from the baked depth and lights at that
   surface (`LIGHT_VERTEX`); shadow casters sit 8% of the radius behind it so the camera's views
   do not shadow themselves. `add_impostors(species, range)` moves the meshes to near meshes and
   puts impostors beyond; `make_floor()` does it for bramble and bracken at 15 m. Under path
   tracing VegetationField3D swaps its impostor cells back to the meshes (checked four times a
   second, and at populate), so path tracing loses nothing.
   Oak wood view in the grass bench (`--forest=in --stand=oak --prims`): 3.91M to 2.98M
   triangles a frame; `make_floor` 0.9 s to 1.5 s; about 17 MB of textures for the six
   impostors. Single bramble at 20 and 35 m: impostor and mesh alike.
3. **Measure**: triangles per hectare in the grass bench's heath and beech floors before and
   after, raster and path traced at 100% crop, GPU time on the PC.

## 2. Placement in the background, streamed around the camera

### Where we are

`VegetationField3D.populate()` places the whole rect at once on the main thread: about 0.3 s
for the grass bench's 96 m square with all its species. That grows with area, so a 10 km
square would take minutes and hold every plant in memory.

### What others do

- **Horizon Zero Dawn** (van Muijden, GDC 2017): placement runs on the GPU in compute shaders,
  tile by tile around the camera, from density maps; nothing is stored.
- **Ghost of Tsushima** (Wohllaib, GDC 2021): grass generated per tile in compute each frame.
- **Unreal Engine PCG**: runtime generation on a partitioned grid, with a generation radius
  and a cleanup radius per grid size, time-sliced on worker threads.
- **Frostbite** (Andersson, "Terrain Rendering in Frostbite", SIGGRAPH 2007): a decorator
  system places ground cover per terrain patch as CPU jobs, near the camera only.
- **CryEngine**: procedural vegetation generated per terrain sector at load.

### Plan

1. **Tiles generated on WorkerThreadPool around a centre** (the camera by default), nearest
   first. Placement is already per tile (a Poisson pattern per tile, ranks from hashes), so a
   tile depends only on its own cell and the larger species in the cells around it. A tile
   computes those neighbours' trees and shrubs itself (cheap, deterministic) for footprints and
   shade, so tiles never wait on each other.
2. **A radius per species from its visibility range**: herbs only near, trees much farther, so
   most tiles hold few species. Tiles past the cleanup radius are freed.
3. **Main thread only commits**: MultiMesh creation and node insertion with a per-frame time
   budget, as GrassField3D already does for its tiles (`max_tiles_per_frame`).
4. **Maps**: the canopy, forest floor and far colour maps are written per tile into textures
   that cover the streamed area and are recentred as the camera moves (as the trample field
   does), so ground shaders read the same globals.
5. **populate() stays** for benches and small scenes: it runs the same tile code for the whole
   rect and waits.
6. GPU placement (Horizon) only if the CPU workers do not keep up at a run's speed: the CPU path
   reuses all the rule code and the trees' and snow's readers of the placements.

**Built (2).** `VegetationField3D.streaming`. Placement is split into a read-only setup
(`_make_setup()`, main thread), `_place()` over a tile rect (any thread) and `_commit_species()`
(main thread). Each species gets a halo, worked back from the last species: how far around a
tile it must be placed for every later species, itself placed over its own halo, to see the same
footprints and crowns as in one placement of the whole map. A streamed tile places each species
over the tile plus its halo and keeps only the tile, so it is bit-identical to `populate()`
(vegetation bench `--test`: three species, shade bushes under tree crowns, two centres).
`populate()` runs the same code over the whole rect. Tiles go to WorkerThreadPool nearest
first, as many as there are workers; the main thread adds each tile's species to the scene within
`stream_budget_msec`, only out to that species' visibility range (herbs near, trees all of the
radius), and frees tiles a tile and a half past `stream_radius` (hysteresis). The canopy, stand
shade, forest floor (out to `stream_maps_radius`, 96 m) and far colour (out to `stream_radius`)
maps are computed from the tiles on a worker as the centre moves and only handed over on the
main thread; freed tiles stay alive until that job is done. Other fields read this field's
crowns under a read lock, so a streamed herb layer can shade from a streamed forest.

**Blocks of tiles (24 Dec).** After a camera jump the workers were busy with halos: an 8 m tile of 56 species is placed over
several times its own ground, and its neighbours place the same plants again. While more tiles are missing than there are workers,
a job now takes a block of 2 x 2 or 4 x 4 and the halo is shared. No block is wider than it is far away, so the ground at the
camera still comes a tile at a time: a first version without that rule filled the field sooner but showed the nearest ground
12 s late. Every tile comes out the same (331 of 331 hashes). Three jumps in a 256 m map with `make_floor()`, flowering grasses,
heath and six herbs, 8 m tiles, 80 m radius, 2 ms budget, 4 cloud cores, means of six runs each:

| | Whole field, before | After | First tile, before | After | Nine nearest, before | After |
|---|---|---|---|---|---|---|
| Start | 32.3 s | 20.0 s | 3.2 s | 3.3 s | 3.9 s | 3.9 s |
| Jump of 170 m | 29.0 s | 17.1 s | 0.34 s | 0.30 s | 0.72 s | 0.65 s |
| Jump of 82 m | 11.4 s | 4.0 s | 0.18 s | 0.19 s | 0.40 s | 0.46 s |

In one earlier run with blocks the nine nearest tiles took 4.2 s after the last jump. It did not come back in these six and is not explained.

**Shared ground (24 Dec).** On the 4090 the valley stood without a plant for 11 s after a camera jump, then gained about a tile
a second. Two causes. The 32 jobs took turns on the 9 threads that low-priority work may use, so none was done until nearly all
were, those of the place left behind included. And a tile there costs 5 to 10 s of processor time, 97% of it halo: 133 species
reach up to 49 m past their tile, so one piece of ground was placed up to 170 times.

- *Order.* A slice belongs to no job: it takes the nearest one waiting. Ground out of the camera's sight waits as if it were half
  the reach farther away, but for the two tiles round it. Jobs more than 1.5 tiles out of reach are dropped. Unreal's runtime
  scattering does the same three things (cells ordered by distance and view direction, a cleanup radius past the generation
  radius; PCG framework, "Using PCG Generation Modes", 5.7); its manual says nothing about teleports.
- *Sharing* (`StreamGround`). What a species leaves to the later ones on a tile (footprints, crowns, logs) is the same whichever
  job places it, as the halo makes sure of, so the first job to need it places it for all. A job places what no other is at, waits
  for the rest, and takes them in rows, the order one placement has. Kept to itself: a tile the job's reach cuts, and a species that
  reads its own earlier plants (a tree under a shade or litter rule, root pits, leaf drifts read before the last tree). The ground is
  dropped behind the camera, and whole when anything the plants read changes.
- *Cheap questions first.* A point whose rank is already above its suitability is done, as later rules only lower it. The bank edge
  rule reads the ground 320 times (1 ms a point, 30% of what was left), so its answer is kept with the ground.

A jump of 200 m in the valley, 4 cloud cores and 32 pool threads, 338 tiles within 78 m (seen once a frame, and frames were seconds apart):

| | Tile at the camera | Within 24 m | Half | Whole |
|---|---|---|---|---|
| Before | 89 s | 138 s | 168 s | 246 s |
| After | 5.7 s | 10 s | 14 s | 17 s |

`docs/bench/plant_jump` times jumps on a small map, and its `--test` compares every streamed tile with one placement of the whole
field: 393 of 393 hold the same plants, and none of 1,080 changed from the scheduling and halos before. In the valley none of the 734 tiles
compared at two places did.
Not timed on the 4090 yet. A coarse stand-in (tiles placed without their halo, swapped when the right ones are in) would be there
sooner still, but its plants would move under the player at every tile's edge; left out until a time from the 4090 asks for it.

Measured (`--stream-cost`: 1 km map, trees with crowns over the 12-species oak floor from
`make_floor()`, 16 m tiles, 200 m radius, running at 6 m/s, 4 cloud cores): about 600 tiles and
600k plants held; the four workers keep up (rarely more than 2 jobs in flight after the start,
which fills the radius in about 3 s); main thread at most 1.5 to 3.9 ms a frame (2 ms budget
plus one tile); handing over the maps 0.6 to 2 ms. Publishing the maps on the main thread had
cost 20 to 29 ms, which is why they moved to a worker.

## 4. Far colour: plant cover for distant terrain

Past about 300 m nothing is placed, but a wooded slope must still read dark green and a meadow
pale. Engines bake a world colour map for the far field (Frostbite's terrain colour map,
Andersson 2007; Far Cry 5's world colour map, McLaren 2018; UE's landscape macro variation).
TerrainMaterial3D's far blend reads `terrain_cover_map` (RGBA8: sRGB cover colour, alpha the
share of ground hidden) and `terrain_cover_rect`.

**Built.** `VegetationField3D.cover_map_enabled` builds it over the whole data map at
`cover_cell` (4 m), from the rules, not the placed plants, so it reaches every kilometre while only
the camera's surroundings are placed. Three layers seen from above: crowns, the plants under
them, the grass under those. Crowns: for each canopy species, the mean shade its crowns cast
over its own Poisson pattern at kept shares 0, 0.1 ... 1 (the same crown profile as
`get_shade_at()`), looked up by density times suitability; the regular spacing covers more ground
than Beer's law with random crowns would (which would need a clumping index, Nilson 1971).
Crowns spread past their trunks, so the crown layer is blurred by the crown radius (mean kept).
Plants with a far colour: count per square metre times their far disc, as `vegetation_far()`
weighs placed plants, by the shade and stand type of those crowns. Grass: `cover_grass`'s rules
and `GrassField3D.get_far_color()`. Suitability is averaged over four points per texel and the
result box-filtered 3 x 3 (premultiplied), so patches a few metres across give their mean cover
rather than speckle. Check (vegetation bench): the expected crown cover is 0.330 against 0.342
under the placed crowns. Cost: about 70 ms on four cores for a square kilometre of oak wood at
4 m (`--stream-cost` saves the map), once per populate or stream start.

**Grass far colour (open).** `get_far_color()` is still the hand-matched blend (base to tip, some
dry, times 0.32). A turbid-medium canopy model (Monsi and Saeki 1953; Ross 1981 G-function; as
in Bruneton and Neyret 2012) was tried against rendered blades in five variants (grass bench
`--far-match`): off by 1.0 to 1.6x, no better than the hand match (0.6 to 1.1x). Most of the
visible step at the grass edge was the bare ground's specular sheen at grazing angles, which the
blades hide: `grass_ground_specular()` (GrassField3D's ground shader code) now lowers the
ground's specular to 0.1 under the sward, and the far meadow matches the blades within 5% in the
default grass (it read pale grey before). Ground shaders that call `grass_ground()` should also
set `SPECULAR = grass_ground_specular(wp, specular)`. Re-matched on 12 Nov after the blades lost
their albedo root ramp (now AO) and went to 120 blades/m2: the blades had turned 7 / 19 / 4% (rgb)
brighter than the far ground; now tip share 0.65 and x0.355, giving blades over far ground of
0.97 / 1.06 / 0.85 (default), 1.01 / 0.97 / 0.89 (dry), 1.01 / 1.12 / 1.03 (lawn), 1.04 / 0.99 /
1.00 (dark); blue is the smallest channel. Lean blades still read 1.45 / 1.45 / 1.93 over the far
ground: a hand fit of colours cannot see geometry (leaning blades turn their faces to the sky).

**Grass far colour from a render (research).** Two established ways to get the far look of a
plant cover from the plants themselves. (a) Render them: impostor baking (Brucks 2018, and this
module's octahedral impostors), as the far colour maps above are baked offline from the world. (b) Trace explicit canopy geometry: Monte Carlo ray tracing
of 3D plant models for canopy reflectance (Raytran, Govaerts and Verstraete 1998; FLIGHT, North
1996; DART, Gastellu-Etchegorry 1996), which beat turbid-medium models where leaves clump or
lean. Both see shape, lean, colour along the blade, shadows inside the sward and the ground
between blades. (b) would re-implement the raster's lighting (Burley diffuse, backlight, AO,
shadow maps) on the CPU and drift whenever the blade shader changes; (a) measures what is drawn.
Plan, (a): GrassField3D renders a patch of its own blades (same material, same packing, no fade
band) in a small private world, over its ground tint, orthographic at a low view elevation
(7 degrees, the view in which a far meadow is seen), lit by a sun at 30 degrees and a procedural
sky, averaged over four sun azimuths round the view; then a white flat ground under the same
light. The effective albedo is the ratio, per channel (linear, HDR target). It runs once after
the blades' look changes, a few frames, and publishes `grass_ground_far`; the cover map takes
it too. Without a renderer (headless, no RenderingDevice) the hand-matched colour stays.

**Built (far colour bake).** As planned, with one correction: the far ground also shows a sheen
and, where the cover is partial, bare soil, so the bake reads the far ground's own material in
white and in black and takes (blades - black) / (white - black). Six views of 3 to 5 frames
(96 x 96, HDR) about 0.4 s after start or after a look setting changes; `get_far_color()` returns
it, `is_far_color_baked()` says so, `far_color_changed` fires and VegetationField3D rebuilds its
cover map. Check (grass bench `--far-match`, undercoat hidden, the albedo the far ground needs
measured with white and black far colours, averaged over sun yaws 60 / 150 / 240 / 330): baked
over needed 0.93 / 0.96 / 0.92 (rgb, default), 1.03 / 1.03 / 1.09 (lean, the hand fit was 1.45 to
1.93 off), 0.90 / 0.87 / 0.88 (dry), 0.92 / 0.96 / 0.81 (lawn), 0.76 / 0.75 / 0.74 (dark). The
hand-matched colour had been fitted to the bench's one sun direction (into the sun): over the
four directions the meadow needs 0.7 to 2.6 times it. Left: one colour for every sun direction.
A sward seen into the sun reads darker than one seen down-sun (the canopy hot spot, Kuusk 1991),
by up to 3.5 times here; a far colour per sun azimuth would need the sun's direction in the
ground shader. Very dark grass bakes about a quarter too dark (unexplained so far).

**Far grass colour by sun direction (research).** A sward is not Lambertian: seen down-sun it
shows its lit faces and few shadows (the hot spot, Kuusk 1991; Gerstl and Simmer 1986), seen
into the sun mostly shadowed sides and backlit edges. Measured canopy BRDFs are described in
the remote-sensing kernels (Roujean, Leroy and Deschamps 1992; Ross-Li, Wanner, Lucht and
Strahler 1995/2000) as a few smooth functions of the sun and view angles; over the azimuth
between them a low-order Fourier series is enough (Walthall et al. 1985 used cos and cos^2).
Here the bake already renders the sward at sun azimuths 0, 90, 180 and 270 degrees from the
view, so it gives c(phi) = a0 + a1 cos(phi) + a2 cos(2 phi) per channel exactly at those four
(a0 the mean, a1 = (front - back) / 2, a2 = (front + back - sides) / 4). Plan: the bake
publishes a1 / a0 and a2 / a0 (`grass_ground_far_lobes`), GrassField3D the sun's direction
from a DirectionalLight3D (`sun_light`, else the first in the scene) and the camera position
(`grass_view`), and the far colour in `grass_ground()` takes the factor 1 + l1 cos(phi) + l2
cos(2 phi), phi between the view and the sun's light, flattened as the sun climbs (no azimuth at
the zenith) and off with no sun. The cover map stays the mean; TerrainMaterial3D's far blend
can take the same factor for its grass share (terrain's file, offered to its thread).

**Far grass colour by sun direction (built).** The bake now renders the sward with the sun at
the four headings and the bare ground white once and black at each heading (nine views, about
30 frames of a 96 x 96 view, once per look change), and publishes the per-channel lobes
(`get_far_color_lobes()`, globals `grass_ground_far_lobe1/2`). The widest field publishes the
sun's heading and strength from `sun_light` (or the first visible DirectionalLight3D of its
world) as `grass_ground_sun` and the camera as `grass_ground_view`, each only when it changes;
`grass_ground()` multiplies the far colour by 1 + s (l1 cos phi + l2 cos 2 phi), bounded at 0.1.
Measured on the default tall grass: l1 about 0.5 to 0.6 (blue 0.7), l2 under 0.1, so a far
meadow is about 1.5x its mean looking down-sun and 0.5x into the sun. The grass bench
(`--far-match`, four sun headings, raster) sees the same swing: the colour the far ground needs
is 2.0x brighter at cos phi = 0.74 than at -0.74, where the lobes give 2.3x, and the spread of
far/needed over the headings falls from 0.39..1.43 to 0.56..0.89. What remains is a level
offset of the bench's region, which lies on a slope facing the camera (seen well above the 7
degree view the bake assumes): the far colour has no view-elevation term yet. Cost: one extra
dot product and a few multiplies in the ground shader where the blades have thinned away.

**Far cover and the light the blades grew in (16 Nov).** A lime band at the tall sward's edge in a
valley scene: the terrain's far cover map took over at 40 m about 1.3x lighter and yellower than
the blades. The bake measures the far colour on open flat ground (light 1), but the blades are
tinted by the light they grew in (VegetationLight: canopy shade times the slope's shortwave
against the map's mean, after Lichtenthaler et al. 2007): darker and bluer in shade, so a valley
floor under high ridges reads darker than the bake. The cover map now gives each grass layer's far
colour the same tint at the texel's light (crown closure and `exposure()`), so the far plain
follows the blades; on open flat ground it is unchanged. `VegetationField3D.get_light_at()` reads
that light from scripts. Ruled out on the way, each by a bench or scene frame: the undercoat, the
herbs' far colours, the turf's brightness (1.07), the AgX tonemap (bench ratios within 3%) and
the bake's sky and sun (about 3%; the bake now copies the scene's sky, ambient and sun energy
anyway, and bakes again when the sun's energy moves by 30%).

**Live-view match (16 Nov).** After those fixes the valley scene still showed the ring past the
band about 1.5x lighter (linear) than the full blades, while the bench at the same sun, eye height
and terrain material matched within 6%. Scene frames ruled out the light tint (`get_light_at()`
1.04 to 1.06 there), fog, the shadow distance, the azimuth lobes (factor 1.04) and the albedo (an
unshaded frame is flat across the band): it is lighting the scene gives the far terrain and not
the blades, or the blades and not the terrain. **Its cause is still unknown.** The fix compensates
for it without explaining it: `GrassField3D.far_match_view` (on by default) reads the frame back
asynchronously (`RenderingDevice.texture_get_data_async`, no stall), compares ground points in the
same direction from the camera where the blades stand full and just past the band (box means
about 1/60 of the frame high and three times as wide, the ratio of the sums' luminance over 12 to 48 pairs (brightness only: the bake's hue holds, and
the blue channel is too small to read well),
since one box of blades varies too much with clumps and gaps; pairs dropped where either
side is bluer than it is green, as sky, haze or water, or where the two differ by more than 2.5x,
as something in front; the whole look dropped when the pairs' interquartile spread passes 80%),
and scales the published far colour's brightness and `grass_ground_far_scale` until they agree within 3%: at
most five rounds of at most 0.8x to 1.25x each, factor 0.5 to 1.5 overall, again when the sun
moves 8 degrees or the camera a field's width. It is a calibration like an auto exposure, so whatever the
real cause turns out to be, finding it should let the factor settle back near 1. Candidates for
that search: the blades' normals and their specular under the scene's sky (the bench's sky is
plainer), and the terrain material's far texture LOD under the scene's camera height.

The ring past the blades in the showcase (16 Nov): the match reads 1.01 there because its pairs (22
and 42 m) both sit before the brightening, which ramps from about 40 to 75 m and holds past 100 m.
The scene ruled out fog, albedo, the live match and the Cover herbs (all capped at 40 m, ramp
unchanged). Also ruled out since: the terrain's far blend start (`far_start_from_vegetation` off,
ramp unchanged), cloud shadow, and SSAO, SSIL and SDFGI (all off in the scene). An unshaded frame
is flat (albedo about 72 near, 66 far), so the ramp is lighting: lit over unshaded rises from about
0.8 at 45 m to 1.17 past 100 m. Terrain detail normals change flat ground by under 1% on the rocks
bench at both 640 and 1280 wide, so they are a weak suspect. Open: one batch of single-toggle
stills (no detail octaves, no sun shadow, no sky occlusion, grid mesh, clear weather, no plants,
1280x720, grass radius 80) to find the term that moves it.

## 5. Heavy meshes cut into small cells (30 Nov)

Problem (trees thread, showcase `--view=meadow`): out of memory on the first frame. The camera stood inside one
128 m forest tile, and about 29 cliff yews across the whole tile drew at full detail (68M triangles).

Cause: Godot picks a MultiMesh's mesh LOD once for the whole instance, from the distance between the camera and the
MultiMesh's box (`RenderForwardClustered::_fill_render_list`: the distance to the nearest point of
`transformed_aabb`, zero inside it). A tile drawn as one MultiMesh puts every tree in it at the camera's own LOD
when the camera is inside. Near meshes and ranged species were already cut into cells (`near_cell`,
`range_cell`); heavy species with neither were not.

The established approach: group instances into small spatial clusters, each culled and given its LOD on its own.
Unreal's hierarchical instanced static meshes keep a static hierarchy over the instances "to accelerate the
culling and LOD process", and apply LODs per instance, where a plain instanced mesh applied them to the whole
component's bounds (Unreal Engine documentation, "Instanced Static Mesh Component").

Built: `VegetationField3D._commit_species()` cuts a species whose mesh has more than `HEAVY_TRIANGLES` (50k)
triangles into cells of at most `HEAVY_CELL` (16 m). Past two cells the nearest-point distance is within a factor
1.5 of each tree's own, and only the trees in the camera's own cell (within about 16 m) take LOD 0, which they
would anyway. Cells are draw calls, so only heavy meshes are cut. Test: vegetation `--test=bamboo`, "heavy
meshes": a 128 m tile's bamboo (62k triangles) in cells no wider than 16 m.

Follow-up (trees, 30 Nov): cutting every tile in range into 16 m cells raised the meadow's memory after setup from
about 7.0 to 8.0 GB (more cells, each a MultiMesh and node). Cells now follow the tile's distance, as a quadtree's
nodes grow with distance: a tile `d` metres off is cut into cells of about `d / 2` (powers of two from 16 m, whole
tiles from about two tiles off), which keeps a cell's nearest point within about 1.7 times each tree's own distance.
A tile is recut only when its distance band changes. Test: "heavy meshes streamed".

## 6. Streaming sources (3 Dec)

VegetationField3D and GrassField3D load round every `StreamingSource3D` view, not only the camera
(docs/ideas/world-links.md, "Streaming sources"; the same shape as Unreal's World Partition streaming
sources). A tile is wanted where any view's capsule reaches it (`margin_xz <= 0`), queued in the views'
priority order (`order_xz`), and dropped once it is a tile and a half past every view. Each tile's LOD and a
species' committed eye come from the nearest view, so a second viewer gets the finest plants it needs. The
far shell, far trees and maps still follow the camera. Bench: docs/bench/vegetation `--test`,
"streaming sources".

### The step over placed tiles (24 Dec)

Every frame the field looks whether a placed tile needs a species added, thinned less or freed. On the 4090 that step of the
valley's ground cover (133 species, 360 tiles) filled its whole allowance of 3 ms on every walking frame, and took 0.4 ms or
less standing. Counted in `docs/bench/vegetation/tile_scan_test.gd` (130 species, 390 tiles, 4 m/s):

- A tile holds 12 to 20 of the species. The others were "built" with nothing in them, and built again each time their share
  of plants grew: over 110 a frame.
- A tile was queued once for each species that waited, and each entry went through all species: 180 entries a frame for some
  12 tiles.
- The placement's scratch grids were freed with the job on the main thread: thousands of small lists, up to 6 ms in a frame.
- The triangles of every heavy mesh were counted again each frame, instanced parts and all, to choose its cells: in a profile
  of the valley walk (cloud, 17 to 28 tiles) 1.6% of the main thread, more than half of what was left of this step.

Now a tile keeps only the species it holds, side by side in memory (data-oriented design: Acton, CppCon 2014), is queued
once, and the worker frees its own grids. Heavy meshes are counted every 64 frames. A species with a crown stays in the list where a tile has none of it, because the
far trees ask which species a tile stands for.

| Step, microseconds (cloud) | Mean | Median | 95th percentile |
| --- | --- | --- | --- |
| Before | 1,230 | 857 | 3,479 |
| After | 266 | 235 | 443 |

The same plants stand: compared at eleven places over 20 m with the field at rest (`PLACED` lines). The counters
`plant_kinds_looked` and `plant_kinds_built` show the step in any scene: looked at per frame should be near tiles x species
held.

## 7. Shadow texel levels (9 Dec)

Problem (shadow census, meadow bamboo shot 2560x1440, 9 Dec): the sun's cascades were front-end bound and their
triangles came mostly from small meadow herbs. Silver grass drew 9 to 19k leaf triangles a plant into cascades
whose texels are 3 to 15 cm, mugwort about 1.7k and field horsetail 2.3k (its whorls are a stem surface that
meshoptimizer collapses away past 11 cm, losing the shadow).

Why the chains stop: the card chain's error is how far a dropped card's area moves, about its length. Silver grass
blades are 22 cm long but about 0.5 cm wide, so the chain keeps nearly every blade until the error passes a metre.
A shadow texel only records how much of it the blades cover.

The established approach for detail finer than the target's sample: keep a stratified share of the elements and
grow the survivors so the covered area holds (Cook, Halstead, Planck and Ryu 2007, "Stochastic Simplification of
Aggregate Detail"; the card chain's own Preserve Area). For shadows the sample is the texel. Unreal 5.7's Nanite
Foliage turns distant foliage into coverage voxels sized to the view and shadow resolution for the same reason.

Built: `PlantGenerator._shadow_texel_mesh()`. For every surface with at least 24 islands (leaf cards, stems,
tepals), each island's area, axis, width and midline (three or four segments) are measured. Level k keeps the
islands ranked below k (the card chain's Weyl rank) and draws each as a strip along its midline, widened by 1/k
so its area holds. Flat cards keep their own plane. Closed tubes take a strip of half their surface, turned about
their axis by rank, since a tube's mean projection is a quarter of its surface and a card's half. The level's
error is the larger of the mean grown width and the strips' bend (nine islands in ten within it), so a level is
picked only where a strip is no wider than a texel. The strips sit on their own vertices with CUSTOM0.w 0, so the
shader's card reduction and card wind leave them alone and the main bend still moves them.

They go into `ArrayMesh.shadow_mesh`: the surface's arrays plus the strips, its own chain, then the shadow
levels, kept monotonic. Surfaces without islands get a one-triangle position-only stand-in. Forward+ draws a
shadow mesh surface that has the surface's own vertex format in shadow passes only, never the camera's depth
prepass, with the surface's own material and its own LODs (`rendering/mesh_lod/lod_change/shadow_only_meshes`,
on). The importer's position-only shadow meshes keep their old path. The cascade's texel floor
(`shadow_texel_lod`) picks the level.

## 8. One triangle a leaf, and stems that kept every triangle (23 Dec)

Counted in the meadow bench's raster view (1280x720): 46,260 plant parts in the camera, 8.6 of its 12.7 M triangles. 94%
of the parts' triangles were leaves at the four-triangle level (section 1), on parts more than 8 m away: a bamboo leaf is
1 cm wide, about a pixel at 9 m, and no level lay between four triangles a leaf and dropping leaves. Culling each part to
the view would save 8 to 11%, picking each part's own level by its own distance 7%.

What others do:

- **NVIDIA, HPG 2026** ("Real-time Path Tracing of Massive Dynamic Foliage"): contraction held under the size at which a
  leaf would vanish, a one-pixel error for the change.
- **Nanite** (UE 5.1 to 5.6 Preserve Area; UE 5.7 Nanite Foliage voxels): the area simplification takes is given back to
  the triangles that stay, or the cluster becomes voxels where those have the lower error.
- **Cook, Halstead, Planck and Ryu 2007**: aggregate detail keeps its look while its area does.

`_card_triangle()` makes each leaf one triangle: base to tip along the leaf, its area at the wide end (base or tip,
whichever the leaf's area lies nearer). Its three vertices are its own, with uv, colour and normal from a plane fitted over
the leaf by area: on the blade's own edge vertices, whose normals are cupped, it shaded darker. The level's error is the
farthest the two outlines lie apart, so it comes in where that is under a pixel. Closed pieces, and leaves whose outline
would move by more than a quarter of the mean leaf length, keep their triangles. The levels that drop leaves by rank follow
from there.

Bamboo stems had no level at all: 35,584 triangles at any distance. The builder grows each twig, measures it and takes it
back out, but left the twig's stem in the list `_feature_lods()` reads, so stems were counted twice and every level came
out larger than the mesh. The list is now taken back too, the placed twigs and the culm are in it, and a stem that shares
triangles with one already taken is skipped. A culm (14 or 12 sides) goes to half its sides once the error reaches how far
their flats lie inside the round, and to three at half the radius, as before.

| | Before | After |
| --- | --- | --- |
| Bamboo twig, leaves | 264, 132, then dropping leaves from 35 m | 264, 132 (0.8 mm), 33 (1.3 cm), then dropping leaves |
| Bamboo stems | 35,584 | 35,584, 22,536 (1.3 mm), 16,146 (1 cm), 11,568 (3.4 cm) |

Same meadow view after: the parts draw 0.9 M triangles (4.1 M before), all plants 3.9 M (8.2 M), in the same phase of
the same frame. Bamboo crowns at 100% crop look the same; in a test scene they cover 1.9% less, since leaves of one branchlet share
their wide ends, and are 1 to 3% brighter. Path traced pictures are bit for bit the same: the path tracer keeps the full
mesh. The sun's shadows barely change (6.64 to 6.61 M): they take the shadow levels of section 7. No GPU time measured yet.

## 9. Petals, seeds and thin stems (23 Dec)

`_feature_lods()` simplified what is not a leaf as one connected surface. A flower head is hundreds of separate pieces of a
few triangles each, which edge collapse can't join, so its levels ended where each piece was at its smallest: tufted
hair-grass 39,984 petal triangles at any distance, meadow foxtail 16,688, meadowsweet 14,580.

Built after the same work as section 8 (Cook et al. 2007 stochastic simplification; Nanite's Preserve Area): each
connected piece, and each stem tube, becomes one triangle where that moves its outline by less than the level's error.
Of the pieces no longer than the error, a share is kept by rank and grown by the square root of
the area dropped, so the total holds.

- A piece that faces many ways (a cup, a seed) shows from any side a quarter of a closed body's area on average (Cauchy).
  Its triangle takes that area, and the facing and normal of one of the piece's own triangles, drawn by area: over a
  plant's many pieces the share seen from the side and from above stays that of the full flower. With one facing fitted
  to the piece, every meadowsweet cup faced up and vanished from the side.
- Plants outside `VegetationField3D` were drawn through the cluster hierarchy (`rendering/gpu_driven/cluster_lod`), whose
  edge collapse drops small pieces: hair-grass at 6 m kept 69 of 1,969 flower pixels. `PlantGenerator` meshes now opt out,
  as `TreeGenerator`'s do, and use the levels above.

Triangles over all 405 plant surfaces, one of each, by the level's error:

| | 5 mm | 2 cm | 5 cm |
| --- | --- | --- | --- |
| Before | 754,000 | 533,000 | 454,000 |
| After | 514,000 | 191,000 | 90,000 |

Ten flowering species at 1.5 to 60 m, raster: the mean colour of each distance band is within 0.5% of the full flowers'; one
species' lane (background included) is off by up to 2.3%.

The meadow bench's view, on top of section 8, same frame: camera plant triangles 9.93 to 9.30 M, the sun's cascades 2 and
3 33.5 to 31.0 M, 4 to 6 43.1 to 37.7 M. The full meshes, which the path tracer draws, are the same triangle by triangle
for all 405 surfaces. No GPU time measured yet.

## 10. The rows of a blade (23 Dec)

A blade is a strip of rows, three vertices each (margin, midrib, margin), as many as its nearest view needs. The first
level that drew it with fewer was the flat one, four triangles a leaf, and it waits for the leaf of the plant that bends
the most: a silver grass drew 40 triangles a blade until its error was 10 cm (90 m at 1080p), a raspberry bush 56 a
leaflet until 1.6 cm.

The levels before it now keep, blade by blade, only the rows the bend and the outline need: from each row the longest span
that stays within the level's error on both margins and the midrib (polygonal approximation, Imai and Iri 1988), as long
as the leaf holds its area within a tenth (each span has its share of that, by the rows it covers). The area test keeps a blade that is narrower than the error at its width,
the same aim as Nanite's Preserve Area. No vertices are added, and a level is kept only where it saves a quarter.

The flat level had a fault of its own. Its four triangles join a leaf's widest points, and on a long blade that bends over
those lie across the bend: a nodding sedge's leaves held 14 times their area, tufted hair-grass and silver grass 6 times,
reed 2.5. Far grasses stood thicker than near ones. A blade whose flat outline holds over 110% of its area now keeps its
rows there as well. So does one that has no such outline (its widest point at its foot, or bent all to one side), which
kept every triangle.

Triangles over all 405 plant surfaces, one of each, by the level's error:

| | 5 mm | 2 cm | 5 cm |
| --- | --- | --- | --- |
| Section 9 | 514,000 | 191,000 | 90,000 |
| Now | 450,000 | 173,000 | 78,000 |

Six tall species, raster at 1080p, leaf pixels as a share of what every triangle draws, one distance at a time:

| | 10 m | 20 m | 40 m | 70 m | 110 m |
| --- | --- | --- | --- | --- | --- |
| Section 9 | 1.00 | 0.99 | 1.64 | 1.71 | 2.09 |
| Now | 0.98 | 0.96 | 0.93 | 1.03 | 0.85 |

At 110 m the six plants cover 117 pixels together, so that column is rough.

### Levels measured in bent poses (24 Dec)

`plant_pose()` turns every vertex about its organ's foot by its own weight, so a straight blade or stem curves in the wind.
A level that had dropped the vertices between its ends, right at rest, stood straight beside it. The errors of rows, flat
leaves, one-triangle pieces and stem rings are now the largest over five poses: at rest, and leaned to four sides as far as
the plant goes in a strong wind (its own measured bend at 12 m/s) or by half of a full press, whichever is more.

Farthest the outline moves between every triangle and the level drawn (99.9th percentile, 1080p, pixels; a thin blade that
falls between samples counts too, so some 4 px are there at rest):

| Pressed flat | False oat, 5 m | False oat, 9 m | Bracken, 9 m | False oat, 16 m |
| --- | --- | --- | --- | --- |
| At rest only | 11.0 | 9.8 | 10.0 | 13.9 |
| Bent too | 1.4 | 6.1 | 6.1 | 10.8 |

It costs triangles: 18 common meadow plants together 87,000 to 101,000 at 5 mm, 26,000 to 31,000 at 2 cm. In the wind only
would be 97,000 and 28,000.

## 11. Every leaf at its own error, and the eight bands (24 Dec)

Counted in the valley, standing on its slope (1920x1080, every plant inside the view, hidden ones too): 9.4 M plant
triangles in 159,000 copies. No one plant leads: Yorkshire fog 28%, leaf litter 14%, false oat grass 11%, bell heather 7%.
Four faults of the levels showed in the count.

**A level waited for its worst leaf.** Section 8's one triangle a leaf, and section 4's flat leaf before it, came in where the
last leaf of the plant lay within the error. Dry grass went from 288 triangles (1.7 cm) to 110 (4.2 cm), leaf litter from 308
(0.9 mm) to 75 (1.6 cm). `_card_row_lods()` now draws each leaf as its one triangle where that leaf's own error allows, else
flat or by the rows it needs, whichever is fewer. In `_feature_lods()` each connected piece takes the fewest triangles any
simplification left it with 95% of its own area, where one area for the whole surface let one piece hold back the rest. A
third simplification lets outlines move within the error: with them locked, a dead leaf's lobes kept 15 triangles until the
whole leaf became one. Choosing by the piece is what Nanite does by cluster (Karis et al. 2021) and NVIDIA's foliage
simplifier by feature (HPG 2026). Levels are now tried at errors 1.25 apart, not 1.5; one is kept where it saves a
fifth.

Triangles over all 400 plant surfaces, one of each, by the level's error, as a share of what they were:

| 1 mm | 1.5 mm | 2.3 mm | 3.5 mm | 5.4 mm | 8 mm | 1.2 cm | 1.9 cm | 2.9 cm | 4.4 cm | 6.6 cm | 10 cm |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0.90 | 0.85 | 0.97 | 0.96 | 0.91 | 0.89 | 0.81 | 0.79 | 0.92 | 0.93 | 0.90 | 0.96 |

**Triangles without area.** A blade is laid in rows of three vertices, and where it ends in a point the last row's three lie in
one place, so two of the four triangles before it have no area. A floret of two short rows, pointed at both ends, has as many
of those as real ones. Over one of each plant that was 263,551 of 1,601,072 triangles (16%), and half of a Yorkshire fog's,
meadow foxtail's or tufted hair-grass's florets, in the full mesh and in every level that kept a blade's rows. They cover no pixel
and no ray meets them, but the vertex work, the primitive cull and the memory are paid. `_empty_triangle()` finds a triangle
with two corners in one place and at one wind weight, which stays empty in every pose, and none is stored any more; the count is
now 1,337,521. Pieces are still joined through them (two glumes that meet in a point stay one piece, and so become one triangle).

Triangles over the same surfaces after this and with levels kept for a fifth, as a share of the table above's:

| 1 mm | 1.5 mm | 2.3 mm | 3.5 mm | 5.4 mm | 8 mm | 1.2 cm | 1.9 cm | 2.9 cm | 4.4 cm | 6.6 cm | 10 cm |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0.88 | 0.89 | 0.90 | 0.91 | 0.92 | 0.89 | 0.89 | 0.91 | 0.91 | 0.93 | 0.93 | 0.94 |

**A box for far levels, measured from near.** The cull picks a copy's level by the distance to the mesh's box, and that
box held every vertex, also those that only far levels use: a few pieces grown for many (`_feature_lods()`), one
triangle for a leaf. Over the plants its diagonal was 1.04 times the plant's own in the median, 1.47 at the ninth decile
and 2.5 at most, so a heather 29 cm tall had a box from 34 cm under the ground to 86 cm. Copies counted as nearer than
they were. `generate()` now keeps the box of the full mesh (`plant_shape_aabb`) and tells the renderer
(`RenderingServer.mesh_set_lod_aabb()`); the vegetation field's own measures of a plant (crown top, spread, the far
shell's height) read the same box. The culling boxes still hold every pose and every level.
29 size checks of `docs/bench/plants --test` had failed on the larger box; one still does.

**A patch drew eight levels in a row.** A culled MultiMesh sorts its records into eight bands (gpu-driven-plants.md, step 3b),
which were the nearest record's level and the seven after it. A patch the camera stands in starts at the full mesh, and a
grass has 13 to 16 levels, so its records past the eighth all drew that one: Yorkshire fog's stems 258 triangles at 50
to 90 m where 100 to 149 would do. `MultiMeshBandLevels` picks the seven levels after the first that save the most: a level is worth the triangles it
saves over the one before, times the ground its records lie on, and the least worth is left out until eight bands remain. A
record whose level is left out draws the next finer one, so no error grows. The same choice serves Forward+, Mobile and the
sun's cascades in one job, which before fell back to a job a cascade past eight levels. For a mesh drawn as shared parts (a
tree's shoots, a gorse's spines) a level's triangles are its mesh's times the parts it keeps, as many of its levels only leave
parts out.

Counted on the valley's slope with its nearest 14 tiles (1920x1080, 120,000 copies in view, cluster culling off so that every
plant is counted): 5.17 M triangles before, 4.02 M after, 22% fewer; without the 0.49 M of the lawn's patches, 4.68 M to 3.53 M.
The box alone is 1.4% of it.
Four patches of 4,000 plants with the camera inside (Yorkshire fog, false oat, bramble, leaf
litter), more than half of it bramble leaves that had their levels already: 11.9 M to 11.1 M, the same on Mobile to within
1%. The sun's cascades barely change. Pictures of ten kinds against their full meshes are as close as before (mean difference
0.1 to 1.5 of 255), and path traced, old against new differs like two frames of one build.
No GPU time measured yet.

## References

- Epic Games, "Instanced Static Mesh Component", Unreal Engine documentation (hierarchical instanced static meshes).
- SpeedTree documentation, "Level of detail" (leaf reduction and scaling).
- Epic Games, Nanite foliage and "Preserve Area", Unreal Engine 5 documentation.
- Karis, Stubbe and Wihlidal, "Nanite: A Deep Dive", SIGGRAPH 2021 Advances in Real-Time Rendering.
- Brucks, "Octahedral Impostors", 2018.
- Govaerts and Verstraete, "Raytran: a Monte Carlo ray-tracing model to compute light scattering in three-dimensional heterogeneous media", IEEE TGRS 36, 1998.
- Roujean, Leroy and Deschamps, "A bidirectional reflectance model of the Earth's surface for the correction of remote sensing data", JGR 97, 1992.
- Lucht, Schaaf and Strahler, "An algorithm for the retrieval of albedo from space using semiempirical BRDF models", IEEE TGRS 38, 2000.
- Walthall, Norman, Welles, Campbell and Blad, "Simple equation to approximate the bidirectional reflectance from vegetative canopies and bare soil surfaces", Applied Optics 24, 1985.
- Kuusk, "The hot spot effect in plant canopy reflectance", in Photon-Vegetation Interactions, Springer 1991.
- North, "Three-dimensional forest light interaction model using a Monte Carlo method", IEEE TGRS 34, 1996.
- van Muijden, "GPU-Based Procedural Placement in Horizon Zero Dawn", GDC 2017.
- Wohllaib, "Procedural Grass Rendering in Ghost of Tsushima", GDC 2021.
- Andersson, "Terrain Rendering in Frostbite Using Procedural Shader Splatting", SIGGRAPH 2007.
- Epic Games, Procedural Content Generation framework, runtime generation (UE 5.2+).
