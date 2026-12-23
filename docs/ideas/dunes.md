# Dunes in the terrain generator (research, 16 Nov)

The sand work (GroundSurface3D: prints, grains, wind ripples, streamers, wet sand, sheltering) covers the metre
scale and rides on whatever ground it is given. Dunes are the scale above it, from a 5 m foredune to a 300 m star
dune, so they belong to TerrainGenerator3D. Paulo picked "hand dunes to the terrain thread" on the sand card.

## What the established models do

- **Werner 1995 slab model** (Geology 23): sand as slabs on a grid. A slab is lifted and hops a fixed distance
  downwind; it sticks with a higher chance on sand than on bare ground and always in the wind shadow behind a crest
  (about 15 degrees below the horizon). Slopes over the angle of repose (about 34 degrees) avalanche. With only the
  wind regime and the sand supply as inputs it grows barchans, transverse, linear and star dunes (Wasson and Hyde
  1983's supply-by-wind-variability diagram), which is why graphics papers build on it.
- **Paris, Galin, Peytavie, Guérin and Gain 2019, "Desertscape Simulation"** (CGF 38(7)): a layered heightfield
  (bedrock, sand, vegetation) with stochastic saltation events, bounce, reptation and avalanching; the wind is warped
  by the terrain (Venturi speed-up over crests, deflection round obstacles); vegetation raises the repose and traps
  sand, which adds nebkha and parabolic dunes and yardangs on soft rock. The reference for terrain-scale dunes.
- **Taylor and Keyser 2023** (PACMCGIT, real-time sand dune simulation): a GPU Werner-type model, with echo dunes
  in front of cliffs.
- **Nilles, Günther and Müller, GRAPP 2024, "Real-Time Desertscapes Simulation with CUDA"**: Paris 2019 made
  deterministic. Each step moves the expected sand (lift, bounce, advect, deposit, reptation) instead of random
  events, on float heights with bilinear advection and wind shadow (tan 10 to 15 degrees), and a parallel
  eight-neighbour avalanche (repose 33 degrees bare, up to 45 under full vegetation, 68 for bedrock). Bidirectional
  winds with a strength ratio give the dune types. About 1 ms a step at 1024 squared on a desktop GPU; 1000 steps of
  512 squared take half a second. They found Paris's reptation only acted above repose in the reference code.
- **Nilles et al., GRAPP 2025, "Oasis"**: the same with hydraulic erosion and dynamic, competing vegetation on a
  layered map (bedrock, soil, sand, water, humus), and a divergence-free wind by pressure projection.
- **Vegetated coasts**: Baas 2002 and Nield and Baas 2008 (DECAL, a cellular automaton on Werner's slabs) grow
  foredunes, blowouts and parabolic dunes from plants that tolerate burial; Durán and Herrmann 2006 and the Coastal
  Dune Model (Moore et al., Esurf 5, 417, 2017) do it as a continuum with plant growth against sand burial. Foredunes
  form where the beach supplies sand and marram grass traps it; blowouts and parabolic dunes where the cover breaks.
- **Tools**: World Machine and Gaea shape dunes with pattern and erosion nodes rather than a sand model; Houdini
  heightfield setups and asset-store "procedural desert" packs layer dune noises. None gives the dune types from the
  wind, which the slab models do for free.

## How it fits our generator

- **Scale.** The generator's cells are 16 m. Draa and big star or linear dunes (crest spacing 0.5 to 2 km, 50 to
  300 m high) can live on that grid. Barchans (50 to 300 m across), transverse dunes and coastal foredunes (5 to 20 m
  high, 20 to 100 m wide) need 1 to 4 m cells: a dune pass on its own finer grid over the sand areas only, written
  into the ground like the touch-ups, so the 16 m solve does not change.
- **Model.** Deterministic expected-value transport (Nilles 2024) over the random slabs: no RNG, so the same seed gives
  the same dunes everywhere, which our generator promises; it converges in fewer steps. CPU C++ in a fixed order like
  the rest of the generator (the GPU numbers above suggest 512 squared for a few thousand steps runs in seconds to a
  minute on CPU; to be measured).
- **Inputs we already have.** Sand supply: the beach band and Coast/Beach guides, river and outwash sand
  (braidplains), the geology map's loose cover. Wind regime: WeatherMap3D (get_wind_at at 10 m) or a direction and
  spread on the generator. Vegetation: the vegetation module's cover and a marram-type PlantSpecies raise the repose
  and trap sand. Thresholds: the sand work's GroundRipples friction_speed and saltation_flux (Bagnold threshold,
  Lettau) and Raupach's drag partition (shelter_ratio_for) for plant sheltering.
- **Outputs.** Dune heights into the ground; a sand layer in the geology so TerrainMaterial3D draws sand and
  GroundSurface3D's ripples and streamers ride the dunes; slip faces and crest lines for the material (darker lee
  sand, avalanche grain flows); a stability map (bare, partly fixed, fixed) for vegetation.
- **Showcase.** The hanging-valley layout has a beach and a coastal plain: a foredune belt behind the beach, with
  blowouts and a few parabolic dunes where the cover breaks, is the natural place. Full desert fields suit the open
  world (mortal-plane) more than the showcase.

## Options for Paulo

1. Coastal dune belt behind beaches (foredunes, blowouts, parabolic dunes with marram), on a 2 m grid along the coast.
2. Desert dune fields (barchan, transverse, linear, star by wind regime and supply), on their own grid over a
   sand-sea region, with nebkha round shrubs.
3. Both, coastal first (one model, two settings: the same transport with vegetation on or off).

## Built: coastal dune belt (16 Nov, option 3, coastal first)

- `modules/terrain_deform/terrain_dunes.h`: Werner's slabs moved as expected amounts (Nilles 2024), in a fixed order
  so a seed gives the same dunes everywhere. Each step: the dry beach adds sand; every sandy cell out of the wind
  shadow (15 degrees behind a crest) lifts a slab, less under marram; the slab hops downwind and settles a share at
  each landing (more on sand, all in the shadow, more among plants), split bilinearly; slopes past the repose (34
  degrees, 45 under full cover) avalanche over eight neighbours. The wind speeds up over ground standing above its
  surroundings (Jackson and Hunt 1975, as Paris 2019 warp it), lifting more and hopping further, which caps the
  crests. Marram follows Maun's burial response on the deposition averaged over about 30 steps: best under gentle
  burial, dying under heavy burial or erosion (DECAL's rule).
- TerrainGenerator3D `dunes_enabled` (on): the belt is land within `dune_belt_width` of a beach face, on its own
  `dune_cell` grid; supply from the dry beach (`dune_supply` m3 per metre of beach over the run); the wind blows up
  the beaches on average, turned by `dune_wind_angle`; the sea, lakes and river channels swallow sand; marram grows
  behind the beach face in patches (`dune_vegetation`). The sand adds to the ground in `_ground` and to the
  geology's beach sand. `get_dune_height`, `get_dune_stability` (0 bare, 1 fixed) for plants.
- Tiles of 512 m with 128 m aprons run in parallel (WorkerThreadPool), each with the wind up its own beaches and on
  the box of its belt only, blended across the aprons; the result does not depend on the thread count.
- Bench: `--dunes[=steps]`, `--dune-supply`, `--dune-belt`, `--dune-cell`, `--dune-wind`, `--dune-veg`,
  `--dune-map=path.png[,x0,z0,size]` (top view: bare sand tan, marram green).
- Cost: about 0.13 us per cell and step on one core. The hanging-valley coast (4 km, 1500 steps at 2 m) takes 53 s
  on the 4 cloud cores; expect a few seconds on a 16-core desktop. Tuning: full marram stops 90% of the lift; less
  lets most of the sand run off inland as a film, more grows spires.
- Next: desert dune fields (bare sand seas, wind regimes: barchan, transverse, linear, star; nebkha round shrubs).

## Built: desert sand seas (16 Nov, option 3, second half)

- First tried the coastal model's deterministic slabs (Nilles 2024) on bare sand: they left stripes along the grid
  rows and flat plateaus with pits, because every cell moves at once in a fixed order. The stochastic original
  (Werner 1995 as Paris, Galin, Peytavie, Guérin and Gain 2019 run it) does not: `TerrainDuneSea` in
  `terrain_dunes.h` ports Paris's MIT code. A random cell lifts a 10 cm slab unless the shadow behind a crest
  (5 to 15 degrees, within 10 cells) holds it; the slab hops downwind, up to twice as fast up slopes facing the wind,
  and settles at each landing with a chance (60% on sand, 40% on bare ground, certain in the shadow), up to three
  bounces; sand past 33 degrees slides off at the lift and the landing. The grid wraps.
- Two fixes over the original: the shadow marches straight up the wind with bilinear heights instead of along the
  wind's octant, and each slab starts at a random point in its cell. Without them, winds off the grid axes built
  ridges snapped to 45 degrees.
- Lengths and heights are both in cells, so the dunes keep their angles at any `sand_sea_scale` and grow with it:
  crests come some 25 cells apart (100 m at the default 4 m).
- Kinds by wind regime (`sand_sea_kind`): one wind over thick sand gives transverse ridges; one wind over sand gathered
  in low cones gives barchans; two winds 120 degrees apart in turn give linear dunes along their mean; three winds in
  long turns give star-like peaks. All four checked on a 256-cell harness; sand is conserved to the cell.
- Parallel: each step cuts the grid into an even number of row bands at a random offset and runs the even bands side
  by side, then the odd ones (the sublattice decomposition of parallel kinetic Monte Carlo). Bands are at least
  twice the farthest an event reaches (hops, shadow, slides), and each band draws from a hash of seed, step and band,
  so the result is identical on one thread or many. 512 x 512 cells, 300 steps: 55 s on one core, 19 s on four.
- Generator: `sand_seas_enabled` (on; nothing happens until `sand_sea_rect` is set), `sand_sea_depth`,
  `sand_sea_wind_angle`, `sand_sea_scale`, `sand_sea_steps`, `sand_sea_edge`. The sand lies on the generated ground
  (the model's base), filling hollows and sliding off slopes past its repose, so hills stand out of the erg; it
  thins out at the rect's edge (where the base eases to its mean, so the wrapped grid has no step) and on water,
  and adds to the ground and to the geology's sand.
  `get_sand_sea_height()` for placing things.
- Bench: landscape `--sand-sea=x0,z0,w,d` with `--sand-sea-kind`, `--sand-sea-depth`, `--sand-sea-wind`,
  `--sand-sea-scale`, `--sand-sea-steps`; `--dune-map` draws it. terrain_gen `--test` checks it.
- Not yet: nebkha (sand gathered round shrubs), sand seas following a mask instead of a rect, wind from the climate.

## Built: dune cross-section (18 Nov)

Docs wanted crisp brinks and slip faces; the sand sea grew ridges at about 25 degrees on both sides. Werner (1995)
himself notes the basic slab model's steep stoss. Tried offline (256 cells, one wind, 600 steps; stoss/lee medians):

| Rule | Stoss | Lee |
|---|---|---|
| Paris 2019 as built | 24 | 24 |
| Momiji 2000 hop growing with height | 19-20 | 20-21 |
| More bounces, lower settling | 24 | 22 |
| Lift scaled by the stoss slope | 30 | 24 (steeper stoss) |
| Shear from linearised flow (Kroy, Sauermann and Herrmann 2002; as Pelletier 2009 uses it in a slab model) | 12-16 | 22-24 |
| + slides that move only the excess over the repose | 15-16 | 30, 90th percentile 31 |
| + grainfall at the brink | same | slip face at the repose |

Built: the shear tau = 1 + A (H[h'] + B h') along the wind (A 3, B 0.5, Hilbert sum 32 cells each way, slope
smoothed by four 1-2-1 passes as the saturation length, updated every 4 steps on the worker threads) scales the lift
and divides the settling chance; slides move only the excess; a hop that crosses under the 15 degree line from its
path drops there. About 2.2 times the old cost. Bench check: stoss 58% of the sloping sand, lee 90th percentile 34.

## Built: brinks, stoss and sand grain for the desert frame (19 Nov, docs round 5)

- Crest-line sinuosity: one-wind seas are shifted along the wind by a smooth noise of the along-crest coordinate
  (0.6 cell over 10 cells, 0.18 over 3.5), so brinks meander and scallop (grainflow scallops, Hunter 1977;
  crest-line defects, Ewing, Kocurek and Lake 2006).
- The slab model leaves lumps 20-40 m across and a few metres high on the stoss. A first-order normalized
  convolution (Westin, Knutsson and Kikinis 1994: a weighted plane fit per window) smooths them, with no weight on
  slip faces (dropping downwind past about 29 degrees, dilated two cells) or bare ground; a plain weighted mean
  pulled the stoss down beside the excluded crest and left a riser just upwind of the brink.
- Sand buries the ground's detail noise (fades out under 0.2-2 m of sand); boulders under the sand are dropped.
- The terrain material's sand grain is tone only: its 3.5 cm octave lit as an even stamp of dots under a low sun.
  The centimetre relief is GroundSurface3D's wind ripples.

## Next round (19 Nov, research for the card)

1. **Dune proportions.** Our ridges stand about 30 m high every 150 m (height/spacing 0.2, stoss 17-27 degrees near
   the crest). Measured transverse dunes run 0.03-0.1 (Lancaster 1988, 1995: Namib and Gran Desierto; stoss 5-15
   degrees). In the slab model the spacing grows with time as ridges merge (Werner and Kocurek 1999, defect
   dynamics), and the height is capped by the sand available and by the atmospheric boundary layer (Andreotti,
   Fourriere, Ould-Kaddour, Murray and Claudin 2009, Nature). Plan: run the sea longer on a coarser grid (cheap
   now with the shear on worker threads) and cap the crest height by a boundary-layer depth, with a check on the
   spacing and stoss angle from the --dune-map heights. Improves the geometry both renderers draw.
2. **Far terrain shadows in raster.** At a low sun the shadow cascades smear the edges of far cast shadows. Height
   field self-shadowing (Timonen and Westerholm 2010, "Scalable height field self-shadowing"; horizon mapping,
   Max 1988) gives exact sun shadows over the whole Landscape3D at any range from a horizon angle per texel,
   updated as the sun moves. Raster only: the path tracer already traces them.
3. **Nebkha and erg masks.** Sand gathered behind shrubs (nebkha, Tengberg 1995) where vegetation places desert
   plants, and sand seas following a mask (a wind-shadow or sediment map) instead of a rect.
4. Logged earlier: mudflat/fine-sediment mask under salt marsh; compacted soil along vegetation paths; plunging
   cliffs to the swash line (rocks' sea caves).

## Built: nebkhas and erg masks (19 Nov, item 3 of the round)

Nebkhas (coppice dunes) are sand trapped by a single shrub: a dome round the plant and a tail in its lee (a shadow
dune). They form where the sand supply is limited and the plant keeps pace with it: interdune flats, erg margins,
playas. Most are 0.4 to 2 m high and a few metres across (Tengberg 1995, Burkina Faso; Khalaf, Misak and Al-Dousari
1995, Kuwait: most under 1.5 m). The tail runs a few plant heights downwind (Hesp 1981, shadow dunes).

Latest (asked by Paulo, 19 Nov). Cheng, Wu, Pang and Jia 2024 (Plants 13:624, Tengger): mean heights 1.1-1.2 m,
largest 2.7-3.6 m, areas up to hundreds of m2, half-ellipsoid mounds, clustered within some 30 m, where the water
table is 1.5-4 m down; degrading mounds lose height and spread. Charbonneau et al. 2026 (Front. Ecol. Evol.
13:1691144): field mounds near round (L/W 0.99) without tails, flanks 28 degrees on average, wind-tunnel ones
L/W 1.4; height tracks stem count. ViSTA (Mayaud et al. 2017, JGR Earth Surface) is the one model shown to give
nebkha size and spacing (Skeleton Coast), a slow cellular model; not worth porting. No paper gives a tail/height
ratio, so tails vary 0-5 heights.

- **Provider: TerrainGenerator3D.** The mounds belong to the ground, so the generator owns them and adds them to
  get_height. Sites on a jittered 10 m lattice over the sand sea; a site keeps a mound with chance
  0.9 x suitability x patch x `nebkha_density` (default 1), patch a 60 m value noise for the clustering. Suitable means loose sand at the surface, the sea's sand under
  3 m (full under 1 m), surface slope under 12 degrees (full under 5), off water and out of gullies (centre more than 0.5 m below the ground 8 m round).
- **Shape.** Height 0.3 + 3.2 u^2.5 m (mean 1.2, most small). Dome radius max(1 + 1.4 h, 2.4 h) x 1-1.3 (up to
  8 m), profile (1 - q)^1.5, so the steepest flank (1.5 h / r) stays under 32 degrees. A quarter wear down
  (x0.6 high, x1.3 wide). Tail 0 to 5 heights past the dome, narrowing to a third and thinning to nothing, along
  `sand_sea_wind_angle`. Overlaps merge by the highest. The mound sits on the ground as it is (too small to fill a gully,
  and none placed in gullies or channels) and buries boulders lower than twice its depth.
- **Contract.** `get_nebkhas(rect)` returns (x, ground y at the top, z, mound height in m) for each mound whose plant
  stands in the rect; `get_nebkha_height(pos)` is the mound's sand alone. `get_sand_sea_height` stays the sea's
  sand only, so vegetation's dune and mobility reads do not change. Reader: vegetation places one desert shrub on
  each mound top (size growing with the mound's height). Units m; default none outside a sand sea.
- **Masks.** `sand_sea_mask` (Image, red 0 to 1, stretched over `sand_sea_rect`) scales the sea's supply and its
  result, so an erg can follow basins or a drawn outline. A soft mask edge gives a thinning margin, where most
  nebkhas land.
- Cost: one 32 m bucket lookup per get_height call, a handful of mounds each.

## Built: compound dunes (19 Nov, Paulo's pick "big dunes with small dunes on top")

Large ergs carry two scales of dune: draa (megadunes, 300-1000 m apart, 50-150 m high) with ordinary dunes on
their flanks (Wilson 1972; Lancaster 1988, 1995; Kocurek and Ewing 2005). Draa cores are old and largely still while
the small dunes migrate over them (Bristow, Bugler and Parker 2000, Namib linear draa). Games say little: AC Origins
started from a procedural base, then brushes, masks and erosion, "global to detail"; Dune: Awakening (UE 5.2) does
not describe its dunes.

- Tried first: coarse-to-fine (twice the steps on a 2x grid, upsample, a third of the steps on the full grid).
  It gave big smooth dunes with wide bare floors; the small dunes did not form on them even with noise, a longer
  fine stage or a thin mobile layer over the draa.
- Built (`sand_sea_compound`, default on, not for barchans): the coarse run's sand, upsampled, 0.6 of it becomes a
  still core added to the ground under the sea; a fresh cover of 0.6 of the depth then runs the full steps on the
  full grid, so ordinary dunes grow over the draa as over hills. Output is core plus cover.
- Desert bench map (1600 m square, 2 m a pixel): sand power at wavelengths over 300 m 66% (plain 47%), stoss median
  7.8 degrees (12.6), highest 51 m (46). Sea time 138 s against 86 s.
- terrain_gen --test: power at 267-800 m over 80-200 m 4.5 against 2.4 plain (300 steps, 60 m edge), same seed same
  sea.

## Oases (19 Nov, hand-off from Valence's OasisSprings3D, #401)

Desert springs rise where a confined aquifer reaches the floor of a depression (Siwa and Farafra in the Western
Desert; the Great Artesian Basin's mound springs). TerrainGenerator3D is the provider of both the springs and the
ground under them; OasisSprings3D (Valence) sizes each pool by its water balance and draws the water and boils.

- **Springs** (`oasis_count`, default 3 a sand sea): 48 m lattice over the sea, thin sand (under 0.6 m), loose
  sand cover, off water; score = mean ground 120 m round minus the site (over 1 m); the deepest kept 400 m apart.
  Level 0.6 m under the lowest ground within 6 m. `get_springs()` returns (x, level, z, 0).
- **Wiring**: OasisSprings3D.spring_source = the generator; generator.oasis_springs = the OasisSprings3D.
  generate() places the springs, rebuilds the pools and reads each outline (matched to the nearest spring).
- **Hollow**: inside 0.92 of the outline a bed (1 - d^2)^1.2 down to min(2.4, 0.6 + 0.35 R) m, with lumps
  (value noise 1.6 m and 0.7 m, 0.4 and 0.15 m) and seepage runnels fading to nothing at the shore. The first
  runnels were one polar noise patch and read as even spokes in clear water (Valence, 19 Nov). Now each oasis
  has 4 to 9 runnels at uneven angles, each a Gaussian groove 0.5 to 1.4 m wide and 0.1 to 0.25 m deep whose line
  wanders sideways with distance (value noise over 6 m and 2.2 m, about 2.5 m either way); only 2 to 4 reach the
  middle, the rest die out 35 to 75% of the way in, as seepage channels on a spring mound's flank do. The bank's
  contours ease over 6 m from the outline to the outline averaged over some 35 degrees, with 0.4 m of noise, so
  the outline's jags do not run out up the bank as rays; the bed meets the still water at 0.92 of the outline, as Valence asked, so the clipped water edge never
  shows. Past it a 7 degree beach for 3 m, then 24 degrees up to the dunes; the hollow only lowers the ground.
- A pit 0.35 m deep and 0.7 m in radius under each get_vents(i) point (x and z only; the vents' heights land on the
  measured bed a frame later).


## Built: dune slacks over a water table (3 Dec)

Slacks are the wet hollows of a coastal dune field, where the ground lies close to the water table for much of the
year. The dune model has no water table, so deflation never stops and no slack forms. The established treatment:

- **Deflation stops at the water table** (the "Stokes surface"). Luna, Parteli and Herrmann (2012, "Model for a
  dune field with exposed water table", arXiv 1109.0278, Sect. 3): the wind sees max(ground, water table); sand
  moves only above the water table, sand below it moves only by avalanching and incoming deposition, and sand arriving
  at the water is caught at the first cell below it. The cut-off is the water table itself. They name the capillary
  fringe as missing (Sect. 6), and there is no measured offset above it, so the fringe is documented here and skipped.
- **The water table as a recharge mound** (Dupuit-Forchheimer, the textbook unconfined-aquifer solution, e.g. Bear
  1972): between the sea (head = sea level) and a no-flow divide inland at distance L, steady recharge R through sand of
  conductivity K gives h(x)^2 = h0^2 + (R / K) x (2L - x), with h0 the sea level and x the distance from the shore. The
  mound is highest at the divide: about L sqrt(R / K) above the sea. Recharge is the climate's precipitation less
  evapotranspiration (WorldWeather.penman_monteith, already in the engine). Seasons move it by the specific yield:
  dh = dR / Sy.
- **Measured dune-sand values** (Jones, Farr, Low and Etherington, Kenfig dune slacks, Sects. 3.1-3.2): K = 9.16 m/day
  (3.36 to 21.18; literature 8, 10, 11 m/day); specific yield 0.26 (0.25 to 0.35 for coastal dunes); slack water
  levels from about 25 cm over the ground in winter to 45 cm below it in summer (extremes +100 to -100 cm); summer
  from April to mid October.
- **A slack**: ground within the summer water table's reach (the vegetation thread's 10 to 60 cm, from slack ecology),
  flooded in winter. It is exported as a map (depth to the summer water table) for the slack stand (Salix repens, Carex
  nigra, Juncus articulatus) and the material's damp sand.

On the coast template (plain 300 m wide, about 2 m over the sea; R about 300 mm a year, K 9 m/day) the mound rises to
some 2.9 m over the sea at the divide. That is close under the plain's hollows behind the foredune, which is where real
slacks sit.

**As built** (TerrainGenerator3D.dune_slacks, on by default; `_dune_water_table`, terrain_dunes.h `water_table`):

- The mound is solved on the generator's grid over the dune belt: phi = h^2, laplacian(phi) = -2R/K by SOR, the sea at
  h = 0 and lakes at their level, no flow across the belt's inland edge, and h capped at the final ground (seepage).
  The aquifer's base is taken at sea level.
- R is the water balance's annual runoff (the monthly surplus; dune sand sheds none over its surface, so all of it
  soaks in), or river_runoff without a climate. K = 9.16 m/day (Kenfig).
- The dune run reads the summer table (mean - 0.35 m, half the Kenfig range): no lift at or under it, and sand landing
  there stays.
- `get_water_table_depth_at(position)`: depth of the summer table under the final ground (negative: standing water;
  NaN off the belt). Slacks are 0.1 to 0.6 m.
- Coast template probe: the 1.5 m plain behind the foredune comes out as one slack (table at the ground on average,
  0.35 m down in summer); the foredune ridges lie 3 to 9 m over it. The mound uncapped would reach about 5 m (R from the
  template's climate), so the plain is waterlogged, which is what a plain this low over the sea is.
- Skipped (no measured data): the capillary fringe over the table, rivers as drains (bed conductance), a seasonal
  swing from the climate's months (Kenfig's measured range used instead), the fresh-salt interface (Ghyben-Herzberg)
  under a deep sand body.
- Follow-ups: vegetation's slack stand reads the depth; the material's damp sand could read it too.
- Bench: docs/bench/terrain_gen `--test` ("a water table under a low plain makes dune slacks").
