# Plant generator (stage 3a: ground plants)

The grass carpet (grass.md) needs real plants in and between the blades: rosettes, clover,
ferns, sedges and wildflowers. Hand-built placeholder meshes do not sell a meadow. Stage 3a
generates small plants from a few parameters, with random variations per seed, as geometry the
path tracer sees, ready for `VegetationField3D`. Trees and shrubs (stage 3b) reuse the same
parts.

## How others do it

- **Prusinkiewicz and Lindenmayer, *The Algorithmic Beauty of Plants* (1990)**: L-systems. A
  turtle reads a string of modules; branching, phyllotaxis and flower heads come from rewriting
  rules. Powerful but hard to direct: a small rule change moves the whole plant.
- **Prusinkiewicz, Mündermann, Karwowski and Lane, "The use of positional information in the
  modeling of plants" (SIGGRAPH 2001)**: the method used by most production tools since. Every
  attribute of an organ (length, width, insertion angle, bend) is a *function of its position
  along the parent axis*, drawn as a curve. Organs are spaced by integrating a spacing
  function λ(s) (a node each time ∫ds/λ crosses an integer). Phyllotaxis is the divergence
  angle between successive organs: 0 (distichous), 90° (decussate) or 137.5° (the golden angle,
  spiral). Packed organs on a disc (a daisy's florets, a sunflower) follow Vogel (1979):
  θ = n·137.5°, r = c·√n. Stems, leaves and petals are generalized cylinders swept along a
  turtle path with bend rates, twist and a width function; the frame is carried by parallel
  transport, not Frenet frames, so it does not flip.
- **Lintermann and Deussen, "Interactive modeling of plants" (IEEE CG&A 1999)** (Xfrog): the
  same idea as a graph of components (stem, leaf, whorl, phyllotaxis ball, hydra) with
  positional curves. Artists build plants without rules.
- **Weber and Penn, "Creation and rendering of realistic trees" (SIGGRAPH 1995)**: parametric
  recursive branching; stage 3b.
- **Unreal 5.7 Procedural Vegetation Editor**: a node graph (trunk, branch generator, leaf
  placer, leaf shape, fronds, gravity and phototropism bends) with seed variations, output as a
  Nanite mesh with leaves as geometry, or a skeletal assembly (4 to 30+ bones) for wind. Aimed
  at trees and large shrubs; ground cover is out of scope so far.
- **SpeedTree**: the same component graph (generators for trunks, branches, leaves, fronds)
  with per-generator curves; leaves as cutout cards or modelled geometry.
- **Godot**: cosmo_tree_gen (MIT, GDScript, read 8 Nov) is a Weber-Penn-style tree tool with
  leaf cards; nothing for ground plants. Blender's Sapling is Weber-Penn too.

For the path tracer, geometry leaves beat alpha-tested cards: an alpha card needs an any-hit
shader on every ray it touches (opacity micromaps help but are off by default), and a cut-out
outline aliases under ray reconstruction. Small plants have few, small leaves, so modelled
outlines cost little: a 12-segment leaf is about 40 triangles.

## What we build (`modules/vegetation`)

`PlantGenerator` (Resource), Prusinkiewicz-style positional functions over a small set of
components, built in code (no node graph yet):

- **Leaf**: a blade swept along its midrib: outline from a width curve over its length
  (lanceolate, ovate, round, lobed by a sine on the width), fold along the midrib, bend and
  droop along its length, twist, a petiole. Shared by leaves, leaflets, petals and sedge blades.
- **Stem**: a tapered generalized cylinder along a turtle path with bend toward gravity or
  light, parallel-transport frame.
- **Arrangements**: a *rosette* (leaves at the golden angle around the base, size and angle as
  functions of position: dandelion, plantain); a *whorl* (n organs at one node: clover's three
  leaflets, petals); a *phyllotaxis axis* (organs along a stem by λ(s) and a divergence angle:
  fern pinnae, stem leaves); a *Vogel disc* (florets of a daisy head); a *tuft* (blades from
  one point, leaning out: sedges).
- **Presets** for seven meadow plants: dandelion, ribwort plantain, white clover, a fern, a sedge
  tuft, oxeye daisy and buttercup, each with seeds for variations.
- **Output**: an `ArrayMesh` with a surface per material (leaf, stem, petal), vertex colours
  carrying the wind weight (0 at the root, 1 at the tips) and an ambient occlusion guess (darker
  in the rosette's centre), UVs along each organ. Leaves are two-sided geometry with back
  lighting, so light through leaves reads the same in raster and under path tracing.
- `VegetationField3D` places the variants (a `PlantSpecies` with several meshes picks one per
  plant).

Wind: the vertex colour weight drives a sway in the material now; bone wind (stage 4) uses the
same weights.

## Checks

Bench `docs/bench/plants`: every preset at three seeds side by side, raster and path traced at
100% crop; triangle counts per plant; generation time per plant; the meadow bench with the new
plants in place of the placeholders.

## Results

Bench `docs/bench/plants --test`: every preset builds, stands on the ground at a plausible
size, gives the same plant for the same seed and another for another seed. Triangles per plant
(full detail; distance LODs are generated by meshoptimizer as the importer does) and build
time on the cloud CPU:

| plant | triangles | height | build |
|---|---|---|---|
| dandelion | 876 | 0.19 m | 1.6 ms |
| plantain | 680 | 0.28 m | 1.4 ms |
| clover | 448 | 0.08 m | 0.5 ms |
| fern | 4,936 | 0.16 m (arching, 0.64 m across) | 4.0 ms |
| sedge | 1,400 | 0.35 m | 1.8 ms |
| oxeye daisy | 1,504 | 0.45 m | 1.3 ms |
| buttercup | 1,040 | 0.48 m | 1.0 ms |

Raster and path traced frames of all presets match at 100% crop (mean difference 4.4 of 255,
mostly the path tracer's sharper shadows); every leaf, petal and floret is kept
(plant-generator.jpg, plant-presets.jpg).

In the meadow (`docs/bench/grass`, three variants per plant): daisy, buttercup and dandelion
drifts, plantain patches, clover between the tall grass, sedge within 3 m of the pond; about
33,000 plants placed in 110 to 190 ms once. Frame time on the cloud CPU rasteriser, close view:
337 ms against 238 ms for the grass carpet alone, after LODs and visibility ranges (flowers
15 m, plantain 12 m, clover 10 m, sedge 30 m); without LODs it was 723 ms. The CPU rasteriser
is bound by triangles, so this overstates a GPU's cost; GPU timings wait for the PC. The cost
is only paid where plants are placed: the generator adds nothing to scenes that do not use it.

## Leaf textures (stage 3a, detail pass)

Flat-coloured blades read as plastic at close range. Ground vegetation that holds up close in
current games (a medieval open world on CryEngine is the reference most cited for meadows,
along with the earlier Crysis titles, Red Dead Redemption 2, Ghost of Tsushima and Horizon
Forbidden West) shares the same ingredients: a leaf albedo with veins and colour drift, a
normal map that sinks the veins and puckers the blade between them, a translucency map so
light through the leaf shows the veins dark against a glowing blade, and per-plant variation
in colour and wear. Those games paint or scan these; here they are generated per plant from
the same seed, so nothing is authored and every variant differs.

How the generator builds them (`textures`, `texture_size`, default 256):

- **Veins** grow by Runions et al. 2005 open venation: auxin sources scattered over the blade
  pull their nearest vein node, nodes step towards them, sources die when a vein reaches them
  (kill distance 3% of the blade length). Growth leans towards the tip, standing in for the
  marginal growth of the paper, so secondaries leave the midrib at a forward angle. Palmate
  leaves (buttercup) start from five primaries; monocots and petals (plantain, sedge, petals)
  use parallel veins converging at the tip.
- **Vein widths** follow Murray's law (r³ of a vein is the sum of its branches' r³), so the
  midrib tapers and every branch thins towards its tip.
- **Albedo**: the blade colour with drift noise, areoles a touch darker than the veins, paler
  veins (reddish for dandelion), dry yellowed margins that vary along the edge, a few spots,
  white clover's pale chevron, and a warmer base on petals.
- **Normal map** from a height field: veins sunk, the blade raised between them.
  Its tangents follow the UVs (Lengyel 2001), with green pointing up in the image as everywhere in the engine
  (MikkTSpace's sign, `SurfaceTool.generate_tangents()`). Until 24 Dec 2026 the meshes had none: the engine made some up
  from the normals alone, which seldom followed the texture (mean cosine between a tangent and its U direction over
  the 128 presets: 0.09, now 0.97; `docs/bench/plants -- --test` checks each), and green pointed down, so veins could look
  raised as well as sunk. One set of tangents a vertex, shared by every distance level.
  Seen from below the relief turns over: a vein sunk into the upper side stands out of the underside, as in a real leaf.
- **Translucency** into the material's back light texture: the blade glows and the veins block
  it (Sousa, "Vegetation procedural animation and shading in Crysis", GPU Gems 3 ch. 16). The
  path tracer reads the same texture.
- **UVs** are planar across the blade (0.5 at the midrib, 0 and 1 at the widest point), so the
  veins keep their shape when the outline is toothed or lobed; veins fill the outline without
  its teeth and run on into every lobe.

Textures are baked once per preset, surface and seed variant (three per preset) and shared by
every mesh that uses them.

Results: veins, colour drift, margins and clover chevrons are visible at 100% crop in raster and
under path tracing (plant-textures.jpg; mean difference 5 to 9 of 255, the path tracer's
shadows). Cost: about 10 to 30 ms per preset on the first build on the cloud CPU (the bake),
then nothing; memory 0.8 MB per texture set (three 256² RGB maps with mipmaps), so at most
about 5 MB for every preset with petals. Frame time in the meadow (`docs/bench/grass --close`,
`--notex` for the untextured plants) on the cloud CPU rasteriser: 404 ms against 378 ms, the
cost of texture sampling in a software rasteriser; GPU timings wait for the PC. At meadow
distance the plants are small, so the gain shows up close.

Irregular outlines and ageing: see "Aged and irregular leaves" below.

Next: wind on the generated plants (the UV2 weights, stage 4), billboard or impostor LODs for
the far range, and shrubs and trees from the same parts (stage 3b).

## Woodland edge species

Real woods do not stop at a line: a mantle of shrubs and brambles and a fringe of tall herbs and
bracken run along the edge where the light falls off (phytosociology's Saum and Mantel; Dierschke
1974). Three new presets for that band:

- `PRESET_BRACKEN` (Pteridium aquilinum): a few fronds from the rhizome, a bare stipe with a knee,
  then a flat, triangular blade of pinnae longest at the base, each with crowded lobed pinnules
  (Page 1976). 6 to 10k triangles.
- `PRESET_BRAMBLE` (Rubus fruticosus agg.): arching canes that end where the tip comes back to the
  ground (where it roots), compound leaves of three or five toothed leaflets, flowering laterals
  and berry clusters. Up to 27k triangles: the heaviest preset, kept to near views.
- `PRESET_FOXGLOVE` (Digitalis purpurea): a rosette of soft toothed leaves and a secund spike of
  hanging purple bells, buds at the top.

Placement (grass bench `--forest`): canopy shade bands, bramble 0.05 to 0.7, bracken 0.1 to 0.8,
foxglove 0.1 to 0.7, placed right after the trees so the large plants claim their space first.

## Bending under bodies and wind (stage 3c)

Bodies walking through ferns, bracken, brambles and nettles push them aside, and the plants spring
back. No colliders: a game has hundreds of these plants around the player and a physics body for
each is the wrong cost.

How others do it:

- **CryEngine (Crysis, Kingdom Come: Deliverance)**: per-vertex "main bending" of the whole plant
  about its root plus "detail bending" of leaf edges, weighted by painted vertex colours (Sousa,
  GPU Gems 3, ch. 16). Touch bending on bushes adds a few physical branch ropes per instance.
- **Unreal Engine**: Pivot Painter stores each branch's pivot and direction in UV channels, so
  a vertex shader can turn every branch about its own base; interactive foliage is a spring per
  instance.
- **Ghost of Tsushima, Jahrmann and Wimmer 2017**: grass reads a trample texture around the
  player: a bend vector per texel that relaxes back over time.

What we build (one ShaderMaterial shared by all generated plants, so the path tracer sees the
same bend through its vertex capture):

- **One trample field for the whole ground cover.** GrassField3D already keeps the field for its
  blades (bodies in the `grass_trample` group, half-life recovery). It now publishes it as the
  global uniforms `grass_trample_map` and `grass_trample_rect`, with its fallback wind in
  `grass_wind`; every plant reads them. Nothing new runs on the CPU.
- **Organs turn about their own base (the Pivot Painter idea, done by the generator).** Each
  part that starts on the ground (a frond from the rhizome, a bramble cane from the crown, a
  nettle stem, a rosette leaf) starts an organ; everything grown on it belongs to it. UV2.y packs
  the organ's base (heading and distance from the plant's origin); UV2.x is the bend weight,
  0 at the base, 1 at the tips.
- **Push direction from the organ's base and the part.** The field is read at the organ's base
  and at the vertex (two fetches); the strength is the larger, so a frond lying across a boot goes
  down with it.
- **Upright parts lean, spreading parts lie down and swing.** Leaning a horizontal frond
  sideways about a horizontal axis rolls it over. So the push splits: upright parts lean about
  their base along it; parts that reach out from the base are laid down by its outward share and
  swung about the vertical by its sideways share; a body never folds a part back over its base.
  Parts laid past flat stay above the ground.
- **Stiffness per plant**: bramble 4, bracken 2.5, moss and litter 50 (they do not bend), the
  rest 1.5 (relative to grass). Maximum lean 1.2 / sqrt(stiffness) rad.
- **Wind**: the same rotation, from WeatherMap3D's wind (gusts, canopy) or the grass's fallback
  wind, with a few millimetres of leaf flutter along the normal (Sousa's detail bending).
- **Shading kept**: the fragment code is BaseMaterial3D's (leaf textures, back light, wetness,
  snow on faces that look up), so nothing is lost from the old StandardMaterial3D.

Checks (plants bench, CPU renderer, 1280x720):

- No push, no wind: raster frames match the old StandardMaterial3D to a mean difference below
  0.013 of 255 (bracken, bramble, foxglove).
- Frame time of all 60 plants: 111 to 125 ms before and after (the vertex work is lost in the
  noise). GPU timing waits for the desktop (`--push`, `--wind`).
- `--push --still` against `--push`: the stood-on nettle opens around the boot, bramble canes
  are laid aside, neighbours outside the field do not move.

Open: per-vertex sampling of the field costs two texture reads per vertex for every plant inside
the field's rectangle; a far LOD can skip both.

## Aged and irregular leaves (stage 3d)

Generated leaves were all whole, symmetric and green; real ones in a meadow in summer are not.
What a close look at any field shows, with the botany behind it:

- **Insect bites** from the margin. Insects take about 7% of the leaf area of temperate plants
  in a normal year (Kozlov et al. 2015, 1,100 species across 92 sites), most as round notches
  eaten in from the edge by caterpillars and beetles, with a dried rim.
- **Sequential senescence**: a shoot's oldest leaves are its lowest, and they yellow and brown
  first as the plant moves their nitrogen to young leaves (Lim, Kim, Nam 2007).
- **Tip dieback** on grass-like blades (plantain, sedges, grasses): the tip is the oldest tissue
  of a blade that grows from its base, so it dies first.
- **Uneven halves**: the two sides of a blade are never the same width.
- **Holes** (shot-hole fungi, beetles) need alpha cut-out, which costs an any-hit shader per
  ray under path tracing; left out.

Games that paint this by hand put a few worn variants in each atlas. Here each leaf draws its
wear from its own hash (`leaf_wear`, 0 to 1, default 0.5), so the plant's shape does not change
and every leaf differs:

- Asymmetry up to ±12% of the half-width at full wear.
- Bites on leaves longer than 4 cm and wider than 1.5 cm (the rest would not show them): one or
  two circles of 5 to 12% of the leaf's length whose centres sit just outside the margin; the
  leaf gets twice the rows so the notch is drawn. The planar UVs follow the cut outline, so the
  veins stay put. The rim browns a little.
- Yellowing and browning by age: lower leaves are more likely to be old (chance
  `0.3 * wear * (0.3 + 0.7 * lowness)`).
- Dead tips on narrow blades: 5 to 35% of the length.
- The browning travels in the vertex colour's alpha; the plant shader mixes the leaf towards a
  chlorotic yellow, then towards `dead_color`, keeping the texture's brightness (veins stay
  visible), and cuts the back light by up to 70% (dead tissue lets little light through).

Checks (plants bench, `--top --close=10 --wear=1`, and `--test --wear=0` against 0.5):

- Triangles at 0.5: unchanged for most presets; +8% dandelion, nettle +20%, fern +17%,
  bracken +12%, bramble +15% (bites on bigger leaves).
- Frame time of all 60 plants unchanged on the CPU renderer (111 to 125 ms).
- Wear 0 is the previous look exactly.

## Wind sway (stage 4)

The bend shader above already leans every organ about its base with the mean wind (WeatherMap3D
with its gusts and canopy shelter, else the grass's fallback wind). A mean lean alone reads as
plants tilted by a fan. What moves real herbs is turbulence exciting each stem near its own
natural frequency: de Langre (2008) collects measurements from 0.5 Hz for tall soft stems to a
few hertz for short stiff ones, and the motion is an ellipse, larger along the wind than across
it. Games do the same with a per-branch phase (Sousa, GPU Gems 3 ch. 16: main bending plus a
branch oscillation keyed by vertex colour; Unreal's Pivot Painter keys it by branch pivot).

Built (same shader, no new data):

- Each organ rocks about its base on top of the lean: amplitude 22% of the lean, frequency
  `0.9 * sqrt(stiffness) / height^0.6` Hz clamped to 0.5 to 4 Hz, phase hashed from the organ's
  pivot in world space, so neighbouring fronds of one bracken do not move together.
- An ellipse: the across-wind share is 40% of the along-wind one, at a different rate.
- Calm (no wind) costs nothing: the sway is skipped.

Check: plants bench `--wind=5,1.5 --seq=90` at `--fixed-fps 30` (plants-wind.mp4). Frame time
with wind 111 to 143 ms against 125 ms calm on the CPU renderer (noise; the shadow maps redraw
every frame in wind). GPU timing waits for the desktop.

## Wetland species (stage 5)

A pond or a slow river in temperate Europe is ringed by bands set by water depth, the hydrosere
(Spence 1982 for lakes; Keddy 2010): floating-leaved plants in the deeper water, tall emergents
in the shallows, rushes and sedges on the wet shore, then wet meadow or alder carr. The same
bands appear in every open-world swamp worth looking at, and each band is a placement rule on
`water_depth_range` and `water_distance_range`, which the data map already provides.

Four plants carry most of a European wetland edge (sizes from Stace, *New Flora of the British
Isles*; depths from Spence 1982, Grace and Wetzel 1981, Coops and van der Velde 1995):

- **Common reed** (*Phragmites australis*, `PRESET_REED`): culms 1.3 to 2.2 m from a creeping
  rhizome; flat grey-green leaves in two ranks, leaning out and drooping at the tip; a soft
  purplish plume nodding to one side. Water 0 to 1 m (to 2 m in sheltered lakes) and a few
  metres onto wet land.
- **Bulrush, cattail** (*Typha latifolia*, `PRESET_CATTAIL`): fans of strap leaves 1 to 1.8 m
  that twist; a stiff stem with the brown female "cigar" and the male spike right above it (no
  gap, unlike *T. angustifolia*). Water 0.1 to 0.7 m; it gives way to reed deeper.
- **Soft rush** (*Juncus effusus*, `PRESET_RUSH`): a tussock of 45 to 90 glossy leafless stems
  with a pale brown flower cluster bursting from the side about two thirds up. Wet ground, not
  standing water.
- **White water lily** (*Nymphaea alba*, `PRESET_WATER_LILY`): round pads 18 to 30 cm with a
  cleft to the stalk, flat on the water, waxy (roughness 0.35, faint veins), and a few white
  many-petalled flowers with a yellow heart. Water 0.4 to 2.5 m. Lilies are rooted in the mud,
  so they stay put; they do not drift with the current.

Floating: `PlantSpecies.floating` sets the plant on the water surface (ground height plus
`get_water_depth_at`), level. The lily's mesh has its origin at the surface; its pads read the
same trample field and wind as everything else (stiffness 50: they barely move).

Bench: grass bench `--swamp` and `--swamp=close`. The bench pond is only 0.75 m deep, so the
bands are squeezed there (reed to 0.45 m) to show every zone; a real lake uses the depths above.

Not built here: the mud of the shore belongs to the granular ground (GroundSurface3D); dead
snags and fallen logs to the trees' deadwood; duckweed and drifting leaves to the water
material; reeds turning straw-coloured in winter waits for a season input.

## Far distance (stage 6)

Before: each species had a `visibility_range`; a whole tile of instances faded out at once by
dithered fade near that range, so plants vanished tile by tile and a stand of bracken or
bramble became bare ground beyond 40 m. What others do:

- Horizon Zero Dawn (van Muijden, GDC 2017): placement is a density field; at distance the
  density threshold rises, so instances drop out one by one in the order of their dither rank,
  shrinking to nothing before they are removed instead of popping.
- Ghost of Tsushima (Wohllaib, GDC 2021, "Procedural Grass Rendering in Ghost of Tsushima"):
  far tiles keep fewer blades and widen the survivors to keep the cover; beyond the grass the
  terrain's own colour is the grass colour, so the field reads to the horizon.
- Far Cry 5 (Carrier, GDC 2018): per-instance fade by distance, and the terrain carries the
  vegetation's tint where the meshes are gone.
- Octahedral impostors (Brucks 2018, Fortnite): baked views on an atlas, right for trees and
  large shrubs (trees thread), too costly per variant for knee-high ground plants that are a few
  pixels tall at the range where they would be used.

What we build:

1. **Thinning by rank, scale-out.** Each instance carries its placement rank (its blue-noise
   dither rank over the local density) and its species' range in its custom data. The plant
   shader keeps a share of instances that falls from 1 at 35% of the range to 0 at the range;
   an instance whose rank passes the share shrinks to nothing over a short window, and the
   survivors grow up to 25% to hold the cover (Ghost of Tsushima's widening). Distance is
   taken from the main camera (`MAIN_CAM_INV_VIEW_MATRIX`), so shadow passes thin the same
   plants. Because ranks are blue noise, the thinned field stays evenly spread.
2. **Tile cut after the last plant.** A tile's visibility range ends just past the species'
   range, where every instance has already shrunk away: no tile pop and no dither fade.
3. **The ground takes over.** `PlantSpecies.far_color` (rgb: the plant's colour seen from above,
   alpha: how much of the ground it hides). VegetationField3D bakes the placed plants into
   `vegetation_far_map` (colour and cover on 1 m cells) and `grass_ground()` blends it in with
   the same curve as the thinning, so a bracken stand stays a rust-green patch to the horizon.
   `make_floor()` sets it for its species from the generator's colours.
4. **Mesh LODs** stay as they were (`PlantGenerator.lods`, the engine's automatic LOD per tile).

## Near detail swap (trees)

Asked by the trees work: conifers carry real needles near the camera and needle sprays (cards)
beyond. Two meshes per variant, same variant order, so each tree keeps its shape across the swap.

- Godot's `visibility_range_begin/end` with fade mode Self is a dithered crossfade per
  instance node, and the engine measures it to the centre of the node's bounds. For a MultiMesh
  that is the centre of the whole tile, so a 16 m tile would swap all its trees at once.
- Built: `PlantSpecies.near_meshes` and `near_range`. For such a species the field splits each
  tile into cells of `near_range / 4` (at least 4 m) and gives every cell two MultiMeshes: the
  near one ends at `near_range`, the far one begins there, both with a margin of 10% (at least
  1 m) and fade mode Self. Inside the margin both draw, dithered in and out, so nothing pops and
  only the trees in a narrow ring pay for both meshes.
- Species without near meshes keep one MultiMesh per tile, as before.

## Tall meadow flowers and seed heads (research)

A summer hay meadow reads from its flowering layer: stems that stand clear of the sward at 0.4
to 1 m, with colour in a few points per square metre, white plates of umbels, and the rust and
brown of ripening seed. The meadow so far stops at about 0.45 m (daisy, buttercup, yarrow) with
grass panicles (cocksfoot, timothy) and dock above; the reference meadows (KCD2's, Crysis') carry
a taller, mixed forb layer. The plants come from the lowland hay meadow: European habitat 6510
(Arrhenatherion) and its British form MG5, *Cynosurus cristatus* - *Centaurea nigra* grassland
(Rodwell 1992), whose constant forbs include common knapweed, oxeye daisy, ribwort plantain,
bird's-foot trefoil and common sorrel, with field scabious and wild carrot on drier, limey soils.
Forms from Stace (2019) and Grime, Hodgson and Hunt (2007):

- **Common knapweed** (*Centaurea nigra*, `PRESET_KNAPWEED`): stiff, branched stems 0.3 to 0.8 m,
  narrow lanceolate leaves (lower ones lobed), heads 2 to 3 cm: a hard dark-brown ball of
  fringed bracts with a brush of purple disc florets and no rays. In seed the brush falls and
  the heads stay as dark knobs.
- **Field scabious** (*Knautia arvensis*, `PRESET_SCABIOUS`): hairy, few-branched stems 0.3 to
  1 m, deeply lobed stem leaves in pairs, flat lilac heads 3 to 4 cm whose outer florets are
  larger (a pincushion with a frill). In seed, a bristly green-brown ball.
- **Wild carrot** (*Daucus carota*, `PRESET_WILD_CARROT`): finely divided, carrot-like leaves,
  ridged stems 0.3 to 1 m, a compound umbel 3 to 7 cm: 20 to 40 rays, each ending in a small
  umbel of white florets, often one dark purple floret in the centre, a ruff of pinnate bracts
  under it. In fruit the rays curve inwards into a hollow "bird's nest".
- **Common sorrel** (*Rumex acetosa*, `PRESET_SORREL`): arrow-shaped (hastate) leaves, a slender
  stem 0.3 to 0.8 m with a narrow branched panicle of tiny whorled flowers that turn red, then
  rust-brown seeds: the red haze over a meadow in early summer.

Modelling: inflorescences as their architecture types (Prusinkiewicz and Lindenmayer 1990,
"The Algorithmic Beauty of Plants", ch. 3 and 4: racemes, panicles, compound umbels, capitula
with Vogel's phyllotaxis; Prusinkiewicz et al. 2007 for the panicle and umbel families),
on the generator's stems, heads and Vogel florets. Each plant is in flower or in seed by its
seed for now (about a quarter in seed), so a meadow shows both; the seasons item will set the
share from `WeatherMap3D.get_season()`. In the grass bench a tall-flowers species in patches
(knapweed with sorrel in the open, scabious and carrot on the drier ground), seen to about 30 m;
then far colour points. Checks: plants bench raster and path traced at 100% crop, triangles
and generation time per plant, the meadow shot.

**Built.** `PRESET_KNAPWEED`, `PRESET_SCABIOUS`, `PRESET_WILD_CARROT`, `PRESET_SORREL` (PRESET_MAX
39). A quarter of each in seed: knapweed keeps its dark knobs, scabious turns to bristly balls,
wild carrot's rays curl up and in and its florets brown (vertex tint), sorrel goes rust-brown.
Plants bench (seed 0): knapweed 568 triangles, 0.64 m, 10 ms; scabious 1,400, 0.78 m, 12 ms;
wild carrot 3,282, 0.84 m, 25 ms; sorrel 1,564, 0.78 m, 21 ms (before the distance LODs). The
plants bench close view now backs off for plants over 0.45 m. Grass bench meadow: two species,
knapweed with sorrel (spacing 0.35 m, patches) and scabious with wild carrot 8 m or more from
water, scale 1.1 to 1.4, seen to 30 m, their far colour a third towards the flower colour:
8,151 and 2,487 plants on the bench meadow, populate 190 to 229 ms, frame 1.46 to 1.70 s on
the CPU rasteriser (GPU timing on the PC).
Path traced (grass bench `--close`): the flowers keep their heads, spires and umbels; with
about 8,000 more wind-moved plants near the camera the path tracer's first builds of the near
grass tiles (500,000 triangles a frame, `RTSchedulerBudgets`) take longer: the near blades were
still missing at 40 frames and in place at 120. Shots from a standing start need the longer warm-up.

## A hit does not pose the plant again (24 Dec 2026)

A path traced hit runs the material's `vertex()` once more, for the varyings its `fragment()` reads. For a plant that was
the whole pose: the wind at the plant and at its leaves, trampling, ruts, snow, fire and thinning, with all their map
reads. The traced surface already has that shape, from its capture (which also restores the position and the frame after
`vertex()`) or its cage. The varyings `fragment()` reads need none of it: the plant's light, root height and tone come from
its record, and the world position is the hit's.

What others do: Unreal evaluates World Position Offset into the ray tracing geometry's own vertices, and stops past a
culling radius, so its hits read a posed mesh. Call of Duty (Olejnik, SIGGRAPH 2026) and RE Engine (GDC 2026) shade path
traced hits with the raster materials through bindless resources. NVIDIA's SER and live state work on Indiana Jones (2025)
counts what a hit carries, registers and spills, as its cost.

- `if (!IN_RAY_TRACING)` round the pose, so it is not in the hit shaders at all.
- A leaf's twist turns its normal alone, which no cage carries. A caged plant's camera hits still work it out; a captured
  one has it in the captured normal (`IN_SHAPED_HIT`). Until now a caged plant's normal took the lean twice, from the cage
  and from the pose.
- `render_mode rt_vertex_hit_no_inputs`: the captures leave out `vertex()`'s inputs, the second copy of every captured
  position and normal (docs/ideas/displaced-hit-varyings.md). The capture budget counts real memory, so more plants keep
  their capture before the far ones go to cages.
- `rt_rest_frame` (raytracing_custom_fragment_inc.glsl) exists only for materials with rest variants. It handed `vertex()`'s
  normal on, so the compiler kept every material's pose. `BERLENGA_PT_HIT_WORK=4`, which times a hit without its
  material, kept it too: its older figures price `fragment()` and the lobes, not `vertex()`.

RADV, offline (`tools/rt_shader_stats`), the herb shader with the frame's flags:

| hit | instructions | memory reads | spilled registers |
|---|---|---|---|
| camera, before | 37,100 | 5,840 | 2,450 |
| camera, now | 26,400 | 3,020 | 1,200 |
| bounce, before | 31,300 | 3,720 | 1,420 |
| bounce, now | 16,600 | 670 | 65 |

Light, rays and the path are about 12,500 of a camera hit, `fragment()` 7,200, the twist's wind 6,700.

### The twist's wind is kept with the plant's pose

How far a leaf twists (`plant_flutter_on()`) depends on the wind at the plant alone: one number a plant, yet every camera hit on
a caged plant worked out gusts, eddies, shelter and terrain for it. It took them where the hit's tet put the plant's root, which the
bend moves, so two leaves of one plant could disagree, and a plant without `INSTANCE_CUSTOM` drew its phase from that place too.
The plant's `vertex()` already runs once a frame at the corners of its cage, so it writes the number, the plant's key and its scale
there (`RT_KEEP_0`, as a grass blade keeps its values,
[grass.md](grass.md), "A hit reads what its blade kept"). `plant_poses.glsl` puts it beside the plant's motion, in the pair of
motion entries its pose has, and the hit finds it by the same pose number: no new binding or flag.

- Leaf sprays (`RenderingServer.mesh_set_parts`) read their stem's.
- A captured plant has the twist in its normals (`IN_SHAPED_HIT`), so its capture stores nothing more.
- A plant traced where it stands without wind (out of view past the rest distance, or `sway_resting_parts` off) has no
  pose: its leaves now stand still as well.

RADV, offline, the shader of a bramble's leaves with the frame's flags (instructions / registers / spilled / memory reads):

| hit | before | now |
|---|---|---|
| camera, leaf | 28,635 / 207 / 1,657 / 3,936 | 23,550 / 185 / 1,122 / 2,776 |
| camera, stem | 26,226 / 193 / 1,098 / 2,836 | 21,389 / 185 / 611 / 1,775 |
| bounce | 16,546 / 152 / 42 / 621 | the same: only camera hits twist |

Checked with the cages bench (lavapipe, 400x225, 2 samples, wind 7 m/s, cages at full detail, a repeat gives the same
pixels):

- Brambles: old and new differ in 14,617 pixels, 4,018 of them by more than 4 of 255, with the same mean (131.299). Against
  the same grove captured whole both are equally far off: 17.19 now, 17.20 before (mean absolute difference).
- Brambles with `INSTANCE_CUSTOM`: 5,195 pixels, 1,718 by more than 4.
- Bamboo crowns, whose sprays are parts: 183 pixels, 11 by more than 4. With the twist forced to 0 it is 13,149 and 7,850, so
  the sprays do read their culm's values.
- The plant pose bench passes: resting plants are off raster by 3% of the wind's sway, as before.

## One shader for textured and plain leaves (24 Dec 2026)

A plant's leaves carry textures, its stems, petals and fruit do not, and the two had a shader each that differed in one
line. In raster that costs a few pipeline switches. For a path tracer it splits the hits: a graphics card shades 32 rays
together only when they hit the same shader.

What others do:

- **What reordering sorts by.** NVIDIA's [Shader Execution Reordering whitepaper](https://d29g4g2dyqv443.cloudfront.net/sites/default/files/akamai/gameworks%2Fser-whitepaper.pdf):
  the shader first, then the application's hint, then where the hit is. It also warns of one large shader with
  many different cases, so only shaders that do the same work should become one.
- **Few shaders.** id Software and NVIDIA on [Doom: The Dark Ages](https://developer.nvidia.com/blog/how-id-software-used-neural-rendering-and-path-tracing-in-doom-the-dark-ages):
  "Keep your total shader count and complexity as low as possible for the best performance."
- **One set for both renderers.** Capcom's [RE Engine path tracer](https://www.docswell.com/s/CAPCOM_RandD/5DM2NL-gdc2026-implementing-real-time-path-tracing-in-re-engine)
  (GDC 2026) shades its hits with one set of material shaders, shared with raster, that find their textures by index.

So the plants have one shader with a `textured` switch in the material. A plain surface asks no texture, and its normal map
is the flat one, which gives back the vertex normal exactly. Instanced parts and spider silk keep shaders of their own:
they place or cut their surface another way.

Counted with rays traced offline through a grassy, planted slope (15,325 plants, 531,285 blades), for each 8 x 4 pixels:

| Different hit shaders | Two plant shaders | One |
|---|---|---|
| Camera ray's hit | 2.39 | 1.92 |
| First bounce | 3.71 | 3.17 |
| Second bounce | 3.06 | 2.64 |

The rest are the ground, the blades and the far shells, which do different work. The hit shader itself stays as large as the
textured one was (25,950 to 26,107 instructions and 185 registers, RADV offline); a plain surface skips the texture part. The
time on a graphics card is not measured yet. `rt_moving_shaders` in the `PERF_FEATURES` line counts the shaders of the moving plants in a real scene
([perf-feature-audit.md](perf-feature-audit.md)).

## References

- Rodwell (ed.), British Plant Communities, vol. 3: Grasslands and montane communities, Cambridge 1992 (MG5).
- Stace, New Flora of the British Isles, 4th ed., 2019.
- Grime, Hodgson and Hunt, Comparative Plant Ecology, 2nd ed., 2007.
- Prusinkiewicz, Erasmus, Lane, Harder and Coen, "Evolution and development of inflorescence architectures", Science 316, 2007.
- Prusinkiewicz, Lindenmayer, *The Algorithmic Beauty of Plants*, 1990.
- Prusinkiewicz, Mündermann, Karwowski, Lane, "The use of positional information in the
  modeling of plants", SIGGRAPH 2001.
- Runions, Fuhrer, Lane, Federl, Rolland-Lagan, Prusinkiewicz, "Modeling and visualization of
  leaf venation patterns", SIGGRAPH 2005.
- Murray, "The physiological principle of minimum work", PNAS 1926 (vein radii).
- Vogel, "A better way to construct the sunflower head", Mathematical Biosciences 1979.
- Sousa, "Vegetation procedural animation and shading in Crysis", GPU Gems 3, ch. 16, 2007.
- Kozlov, Lanta, Zverev, Zvereva, "Global patterns in background losses of woody plant
  foliage to insects", Global Ecology and Biogeography 24, 2015.
- Spence, "The zonation of plants in freshwater lakes", Advances in Ecological Research 12, 1982.
- Keddy, *Wetland Ecology: Principles and Conservation*, 2nd ed., 2010.
- Grace, Wetzel, "Habitat partitioning and competitive displacement in cattails (Typha)",
  American Naturalist 118, 1981.
- Coops, van der Velde, "Seed dispersal, germination and seedling growth of six helophyte
  species in relation to water-level zonation", Freshwater Biology 34, 1995.
- Stace, *New Flora of the British Isles*, 4th ed., 2019.
- de Langre, "Effects of wind on plants", Annual Review of Fluid Mechanics 40, 2008.
- Lim, Kim, Nam, "Leaf senescence", Annual Review of Plant Biology 58, 2007.
- Lindquist, "Pivot Painter 2", Unreal Engine documentation, 2017.
- Jahrmann, Wimmer, "Responsive real-time grass rendering for general 3D scenes", I3D 2017.
- Lintermann, Deussen, "Interactive modeling of plants", IEEE CG&A 1999.
- Weber, Penn, "Creation and rendering of realistic trees", SIGGRAPH 1995.

## Climber leaves

`PlantGenerator.make_climber_leaves(climber, variants = 4)` returns single-leaf meshes for the trees'
vines (TreeGenerator instances them along its climber stems): each lies in local XZ with its base at
the origin, points +Z, is 1 m long, and carries the plant ShaderMaterial (wind, wear, wetness, snow,
sun and shade). `CLIMBER_IVY` (Hedera helix, palmate with shallow lobes, dark glossy, pale veins; also
accepts `PRESET_IVY`), `CLIMBER_CLEMATIS` (Clematis vitalba, pinnate: two pairs of ovate leaflets and
one at the tip on a rachis), `CLIMBER_HONEYSUCKLE` (Lonicera periclymenum, ovate, short-stalked, dull).
Leaf wear is a quarter, so about one leaf in the set is bitten or yellowing.

Instances that carry only a whole number in INSTANCE_CUSTOM.y read as open-ground light (the light
packing reserves 0 for "not recorded").

## Wind from measured values

Every wind parameter of the plant shader comes from a measurement, or from beam physics where none exists.

| Parameter | Value | Source |
|---|---|---|
| Grass, sedge, rush first mode | 2.5 Hz at 0.68 m, f ~ L^-1/2 | Wheat, Py, de Langre and Moulia 2006 (JFM 568); scaling de Langre 2019 (J. Exp. Bot. 70:3521) |
| Herb first mode | 1.05 Hz at 0.69 m, f ~ L^-1/2 | Alfalfa, Py et al. 2006 |
| Damping | grasses 0.15, herbs 0.30, woody 0.10, bamboo 0.086 | Giant reed in leaf (Speck and Spatz 2004); alfalfa (Doare et al. 2004); trees (Watt et al. 2005; Jackson et al. 2019, JRSI 16:20190116) |
| Bamboo culm | 0.5 Hz | Measured in the reference footage (median of the grove's motion spectrum); hollow-culm cantilever 0.55 Hz bare |
| Bamboo lean | 0.012 rad per m/s (`wind_lin`) | Crown drag with Cd 0.1 (Kerzenmacher and Gardiner 1998) on about 12 m2, F L^2 / (2 EI), EI 2.1e4 N m2; linear in U for a streamlining crown (Vogel 1989) |
| Herb lean | 0.0021 U^2 (`wind_bend`, tip offset over height, U at the plant's top) | Alfalfa tip motion, standard deviation 0.0232 h at 2.9 m/s, wind's own 0.65 of its mean (Dupont et al. 2010, JFM 652, Table 2, against Py et al. 2006's field records) |
| Grass-like lean | 0.00087 U^2 | The same canopy drag (Cd 0.2, LAI 3: Dupont et al. 2010, Table 1) on wheat's measured stem stiffness 0.41 N/m against alfalfa's 0.17 (Py et al. 2006, Table 1) |
| Ground mats | no lean | Mosses, crusts, litter, mushrooms, floating leaves, stonecrop: no stem to bend |
| Size | k the same at any height in a group | Stiffness m f0^2 h (Dupont et al. 2010, Eq. 2.3) with f0 ~ h^-1/2 (de Langre 2019) |
| Gusts without a weather map | Kaimal spectrum, L 56.7 m, turbulence intensity 0.3, four bands | Kaimal et al. 1972; Finnigan 2000 (canopy top); Taylor's frozen turbulence |
| Sway amplitude | Davenport resonant part: Kaimal density at f0 over the band pi f0 / (4 zeta) | Same model as GrassField3D; turbulence intensity from the weather, 0.3 without (Finnigan 2000) |
| Branch level | 0.8 to 1.3 Hz, 0.1 rad at 6 m/s, ~ U^(11/6) | Cherry branches, Tadrist et al. 2018 (JRSI 15:20180010) |
| Leaf flutter | 6 to 10 Hz torsion, onset 1.35 m/s, saturating 30% above at pi/4, damping 5% | Tadrist et al. 2018 (cherry 6 Hz, onset); Tadrist et al. 2015 (JFS 56; Ficus 8 to 14 Hz, pi/4 at 5 m/s) |

Measured from the reference clip (30 fps, motion spectra): bamboo grove 0.5 Hz, meadow 0.7 Hz, near grass 1.2 Hz. Clips that
check leaf flutter must be captured at 24 to 30 fps (`--fixed-fps 30`): at 12 fps anything above 6 Hz aliases.

## Bamboo grove edge

Measured, 1 Dec 2026, for the bamboo meadow shot (a leafy wall along a grove's lit side):

- **Crown base.** Moso height to crown base, Zhou et al. 2023 (Front. Plant Sci. 14:1095126, Eq. 14, 1374 culms,
  Yixing): HCB = H / (1 + exp(0.8407 - 0.07922 DBH - 0.0020 BAL - 0.3440 CD)), RMSE 1.13 m, measured 1.4 to 14.3 m.
  An 11 m culm of 9.3 cm sits at about 6 m; competition barely moves it (BAL 0 to 23 m2/ha: under 0.15 m). The culm
  builder draws each culm's crown base from it with the RMSE scatter. A grove edge does not grow leafy culms.
- **New culms.** Moso shoots reach full size in their first season: new culms at an expanding edge average 8.2 cm DBH
  (Song et al. 2022, Forests 13:2159), so no small young culms fill the edge.
- **Edge shrubs.** Moso understory shrubs by importance value (Fu et al. 2026, Plants 15:258, Table 1, Anji):
  Camellia sinensis 26.3 %, Loropetalum chinense 23.8, Camellia japonica 23.0, Smilax china 18.7, Rubus
  corchorifolius 16.0, Rhododendron simsii 12.9. Rubus corchorifolius is PRESET_JUTE_RASPBERRY (Flora of China 9:234);
  tea, camellia, loropetalum and azalea are TreeGenerator's shrubs (2289555a). Each at its share of the importance
  values; Smilax, a climber, is left out.
- **Band.** Shrub abundance and understory density run about twice the interior's at maintained edges (magnitude of
  edge influence 0.33 to 0.38), to about 5 m in (0 to 10 m) (Harper et al. 2005, Conserv. Biol. 19:768, Appendix 1).
  PlantGenerator.make_bamboo_edge puts the shrubs in a 5 m band (patch_ring) on the grove's own patch edges. Shrub
  spacing and density are not measured; the band is drawn closed.

## Grass blades from measured canopy motion (GrassField3D)

1 Dec 2026. The blade's own frequency is 2.5 Hz at 0.68 m (wheat, Py et al. 2006, JFM 568, Table 1), going as the
height to the -1/2 (de Langre 2019), with damping 0.15. The bend was linear in the wind with a hand-set response and a
hand-set flutter on top, and the meadow moved 3 to 4 times as much as the reference. The bend is now quadratic in the
wind (drag), scaled to the measured tip motion of a 0.69 m canopy: standard deviation 0.0232 of the height at 2.9 m/s
at the canopy top (Dupont et al. 2010, JFM 652, Table 2, LES checked against Py et al.'s field records), so
k = 0.0021 per (m/s)^2 of tip offset over height. The flutter is gone. wind_response (default 0.12) still scales it;
the plants' shader reads it as a scale over that default (15 Dec, below).

### Wind audit (15 Dec 2026)

Paulo: every vegetation sway from measured data. Each hand-set wind value in the grass, crop and plant shaders was
replaced:

- Plants' lean was `ws * 0.12 / stiffness` rad (linear, hand-set per species: bramble 4, bracken 2.5, default 1.5). Now
  the measured bend in the table above (`wind_bend`, `wind_lin`); `stiffness` is left for trample and snow only. The
  wind is read at the plant's top, as the measurements were (U(h)), not at two thirds of it. The resonant sway's
  amplitude goes through the same law's slope (2 k U per m/s of gust).
- Plants' hand-set flutter (4 mm along the normal at 6 to 9 Hz) is gone: the cards' measured branch and torsion levels
  (Tadrist et al.) stay. Impostors lean by the source's law, each point turned by its share of the height as the mesh.
- Crops leaned `ws * 0.16 * (0.5..1.5)` capped at 0.32 rad, stubble 3x faster and 0.1 the lean. Now wheat's law
  (0.00087 U^2 at the top, less for stiffer tillers as 1 / f0^2), stubble faster as f ~ L^-1/2, stubble's small lean from
  the slow wind near the ground.
- Gust fronts were bent and made patchy over fixed lengths of 6 to 37 m with a hand time rate. Now over one to four
  canopy heights (Finnigan 2000; Py et al. 2006: 1 < lambda / h < 4), carried downwind at the convection speed.
- No weather map: the hand-set gust (0.45 and 0.2 of the wind on fixed wavelengths) is now four waves from the Kaimal
  spectrum at turbulence intensity 0.3.

Grass blades (16 Dec, Paulo's pick): wheat's law too, 0.00087 U^2 with the wind at the blade's top (was alfalfa's 0.0021
at two thirds of the height), as the blade's frequency is wheat's.

No field measurement of shrub or bamboo culm sway was found (searched 15 Dec); those keep the class law and beam
physics, as the table says.

LeafFall3D looked for the fields' crowns every 2 s. The fields stream their crowns in over the first frames, so a
short clip could end before the first leaf tore off (the impostors only made the first look land earlier, on an empty
field). It now looks again every 0.25 s until it finds some.

## Species mix from survey tables (SpeciesMix)

A meadow is not one grass with flowers sprinkled evenly: each plant grows in its own patches, and how often a
survey finds it says how much ground those patches take. `SpeciesMix` holds a list of `PlantSpecies`, each with
its share of the ground, a patch size and the survey it comes from; `apply()` sets each species' patches
(`patch_scale`, `patch_cover`, `patch_seed`) and `get_placed_frequencies(field)` measures what a field placed
(cells a quarter of the patch size, over the cells holding any plant), to check against the survey.

- Shares from phytosociological tables: `constancy_frequency()` turns a constancy class into the middle of its
  range of stands (Braun-Blanquet 1964): V 0.905, IV 0.705, III 0.505, II 0.305, I 0.105, + 0.03, r 0.01.
- Bamboo meadow: cogon-grass levee grassland, type A1 of Ishida, Ema and Kuroda 2022 (Vegetation Science 39:93,
  Table 2, 112 stands in Hyogo): silver grass, cogon grass and mugwort V; loosestrife and field horsetail IV;
  cinquefoil, paspalum, yellow sorrel, violets, goldenrod and bush clover III; plantain r. These grasslands are
  mown several times a year and stand about 0.5 m tall (Ema et al. 2021, cited there), against more than 1 m
  for uncut silver-grass meadow (Itow 1974).
- Not found: patch sizes (the survey does not size its stands; 4 m drawn).
- Constancy is the share of stands a species turns up in, not how much ground it takes inside one: used as patch
  cover it gave the common species 70-90% of the ground, so the frame looked even. Cover inside a stand comes from
  quadrat tables: Tsutsumi et al. 2022 (PLOS ONE 17:e0275808, S2 Table) list every species' cover (%) in twenty
  1 m quadrats 12.5 m apart in a native semi-natural grassland on Chiburi Island (2019). Most species are thin in
  nearly every quadrat and dense in a few: silver grass in 19 of 20, mean 4.7%, but 25-30% in two and 0.5-3% in
  most; cogon grass 20 of 20, 0.5% in nine, 10-15% in seven; paspalum 1-30%; mugwort 0-10%.
- `set_covers(i, covers)` takes those values; `apply()` then grows the species thin everywhere and dense in
  clumps (drifts, no fine patches): `cover_clumping()` calls the quadrats above the mean cover the clumps, their
  share the drift cover, and the mean cover between them over the mean in them the drift floor (silver grass:
  0.25 and 0.07). The bamboo meadow uses it for silver grass, mugwort, paspalum, loosestrife, yellow sorrel,
  violet and bush clover; horsetail, goldenrod and cinquefoil were not in those quadrats and keep the constancy
  patches. The quadrats are 12.5 m apart, so they give no clump size (still 4 m, drawn). Their grassland is a
  grazed Zoysia pasture, not a mown levee: the species list stays Ishida's, the clumping is Tsutsumi's.

### Silver grass (PRESET_SILVER_GRASS)

Miscanthus sinensis, 138 wild genotypes from south-west China (Front. Plant Sci. 7:802, 2016, Table 2): height
188-205 cm (111-331), 29-43 tillers (4-138), main tiller 5.4-5.8 mm across, 10.5-12.3 internodes, longest leaf
78-82 x 1.6-1.8 cm, flag leaf 32-35 x 0.9-1.0 cm. Lim et al. 2021 (Agronomy 11:900): stems 178-277 cm, 4-6.8 mm.
Built as 20-45 culms 1.1-2.4 m in a 0.25 m radius, 10-12 nodes with alternate linear leaves widest a third of
the way up. Plumes not built yet; clump diameter and panicle length not found.

### Mugwort and field horsetail (PRESET_MUGWORT, PRESET_HORSETAIL)

- Mugwort: Flora of North America (via OregonFlora): stems (40-)60-190 cm, blades (2-)3-10(-12) x 1.8-8 cm,
  pinnately cut, lobes to 20 mm wide; Go Botany: blades 20-120 x 18-80 mm. Barney et al. 2005 (J. Appl. Ecol.
  42:567): ramets 0.89-1.75 m, 30-55 a square metre. Built as two to four stems with a leaf every 3-4 cm,
  pinnately lobed below, small and entire in the top quarter, leafy side shoots up top. Not found: stem
  thickness, leaves per stem, lobe counts (drawn). Flower heads not built.
- Field horsetail, sterile shoots: British pteridophytes DELTA: 20-80 cm, 3-5 mm, 6-19 grooves, about ten or
  twelve simple branches a whorl, spreading to drooping. Malekpour Irde-Mousa 2021: 15.8-39.7 cm, 1.13-1.82 mm,
  11.5-18.9 nodes. Pratt et al. 2024 (Weed Technol., doi 10.1017/wet.2024.62): 180-280 shoots a square metre in
  infested fields. Not found: branch length and angle (drawn: a quarter to a third of the stem low down, short at
  the top). Sheaths not built.

### The rest of the cogon-grass survey list

From Flora of China (iplant.cn mirror) unless noted; flowers built where in season (phenology entries by month).
- Loosestrife (Lysimachia japonica, PRESET_LOOSESTRIFE): stems prostrate 7-15(-30) cm, branched from the base;
  leaves opposite, 1-2.5 x 0.7-2 cm, petiole 2-5 mm; flowers solitary, yellow, 5-8 mm (March, April); internodes
  2-5 cm (Flora Reipublicae Popularis Sinicae).
- Cinquefoil (Potentilla freyniana, PRESET_CINQUEFOIL): basal leaves 4-30 cm with petiole, three leaflets
  (2-5 x 1-3 cm, a Korean flora blog: weaker); flowering stems 8-25 cm, flowers 8-10 mm pale yellow (March to
  June); stolons after flowering.
- Paspalum thunbergii (PRESET_PASPALUM): culms tufted 50-100 cm; blades 10-25 x 0.5-0.8 cm; axis 1-9 cm, racemes
  2-6 of 3-10 cm (May to October).
- Yellow sorrel (Oxalis corniculata, PRESET_YELLOW_SORREL): stems several, creeping, rooting at nodes, to 50 cm;
  petiole 1-8 cm; leaflets obcordate 0.3-1.8 x 0.4-2.3 cm; umbels 1-5 flowers, petals 6-8 mm (February to October).
- Goldenrod (Solidago virgaurea subsp. asiatica, PRESET_GOLDENROD): Jang, Yang and Oh 2012 (Korean J. Pl. Taxon.
  42:40, Table 3): height 40-112 cm, stem 1.5-4.7 mm, middle leaves 6-13 x 1.8-5 cm, upper 4-9 x 0.7-3 cm, heads
  9-230, rays 5-7 of 3.5-6 mm (August, September).
- Bush clover (Lespedeza pilosa, PRESET_BUSH_CLOVER): stems procumbent 60-100 cm, few branches; three leaflets,
  terminal 1.5-2 x 1-1.5 cm, petiole 0.6-1.5 cm; racemes axillary, shorter than the leaves; corolla yellowish white,
  standard 7-8 mm (July to September).
- Not found for any: stems a plant, stem thickness (but goldenrod), plant spacing: drawn.
