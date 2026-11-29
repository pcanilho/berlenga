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
(modules/godot_physx/water/physx_waterfalls_3d.h) draws contact falls (sheet on the rock, self-aeration, Chanson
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
