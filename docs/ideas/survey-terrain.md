# Terrain from survey data

Issue #603. The terrain and vegetation tools build a world from a seed or an imported heightmap and derive the surface,
plants and edges. This adds inputs so a surveyed place (open lidar, land cover, tree positions, kerbs and walls) is
built with the same materials and generators: a surface class map, known plant positions, breaklines and drawn lines.
Order (coordinator, 22 Dec): 1 and 2 first, then breaklines, then drawn lines.

All inputs are plain images and resources. No geodata format enters the engine: a GeoTIFF, shapefile or LAS file is
turned into an image or a record list by the user's own GIS step (GDAL, QGIS, PDAL, lidR), as 3dfier does outside the
engine it feeds.

## What shipping tools and engines do (research, Dec 2026)

Newest first; older sources only where nothing newer exists.

- **Index map plus tint map ("One Material Per Vertex", OMPV).** Activision, "Large Scale Terrain Rendering in Call of
  Duty" (Advances in Real-Time Rendering, SIGGRAPH 2023; first shipped in Black Ops Cold War). The many per-layer alpha
  masks were replaced by two maps: an index map of one byte (now 16 bits, virtualised) per texel holding the most
  prominent layer, and a BC1 colour map holding that texel's RGB tint. The shader gathers the index and colour at the
  four texels around the pixel, weighs each by its bilinear distance, sums the weights of repeated indices (one fetch
  when all four agree), doubles the weights and clamps them to 1, then blends the layers by their reveal (height)
  maps. A 256x256 distortion map jitters the lookup to hide the texel grid. Point-sampled lower mips. This is the
  technique item 1 builds.
- **Terrain3D control map** (Godot, 1.0/1.1, 2025-2026; the terrain the fork already supports by name). A 32-bit
  texel holds a base id, an overlay id and a blend byte, read with a usampler and blended between the neighbouring
  texels by height. Same family as OMPV, with two ids a texel instead of one.
- **Unreal Engine 5.6/5.7 landscape weightmaps and PCG.** Land cover arrives as one weight layer per class (RGBA
  packed weightmaps, imported from per-class PNGs). PCG reads the layers (Landscape Data, physical materials) to drive
  scattering. Third-party GIS importers (Mantle, Oct 2026; Puro) place land cover as painted layers and trees as a
  species-typed data table, optionally scattered by PCG off water and streamed per cell; road polygons are not yet
  imported. Per-layer weights cost one channel a class; the index map costs one byte for up to 256 classes.
- **Houdini 21 heightfields.** Land cover becomes heightfield mask layers; Heightfield Scatter places points by a mask
  and points carry `pscale` and an instance attribute, so known positions are points with attributes instanced in
  Solaris. No variant-by-height step is built in; studios match by attribute.
- **Microsoft Flight Simulator 2020/2024** (Asobo, Fuentes, GDC 2022 "Designing the Terrain System of Flight
  Simulator"): land class from data, aerial imagery as the colour, procedural detail and 3D vegetation from the
  class. The SDK exposes land cover overrides by mask (forum requests 2025 ask for more).
- **World Creator 2026.3 and Gaea 2.2 (2025-2026)** import real elevation (GeoTIFF, HGT, DTED). Neither documents land
  cover or tree import; their masks are generated, not surveyed.
- **3dfier** (Ledoux et al., JOSS 2021): classified 2D polygons lifted onto a point cloud with a rule per class (roads
  smoothed, water flattened, buildings extruded) and the boundaries kept as constrained edges. The model for items 3
  and 4 and for the per-class rules here.
- **Land cover datasets** the class map is meant to take directly: ESA WorldCover 10 m v200 (classes 10 tree cover,
  20 shrubland, 30 grassland, 40 cropland, 50 built-up, 60 bare/sparse, 70 snow and ice, 80 water, 90 herbaceous
  wetland, 95 mangroves, 100 moss and lichen), CORINE, national mapping (OS MasterMap, Dutch BGT) for man-made ground.
  Values up to 255 fit one byte.

## Item 1: surface class map on TerrainMaterial3D

Built as OMPV with the material's own height blend:

- `surface_class_map`: an index image, one byte a texel (red channel, value = class code 0..255), with
  `surface_class_rect` its world rect (x, z, width, depth in metres). Read with nearest filtering; the shader takes the
  four texels around the point, weighs them by bilinear distance, merges repeated codes and doubles and clamps the
  weights (OMPV). Code 0 (and any code the table leaves unmapped) is "no data": the geology and slope rules apply as
  now. Outside the rect nothing changes.
- `surface_classes`: the table from class code to what it is, a PackedInt32Array indexed by code: -1 none (the
  rules), 0..4 the natural layers (rock, scree, soil, alluvium, sand), 5..8 the four new surface slots. So ESA
  WorldCover's 60 (bare) can map to scree or soil, 30 (grassland) to soil, 50 (built-up) to a paving slot.
- Four **surface slots** (`surfaces/0..3`, TerrainMaterialLayer each) for man-made ground: asphalt, paving, gravel,
  concrete by default. They are full layers in the height blend (Mishkinis 2013 height blending, as the natural
  layers), so a kerb of paving meets asphalt along its own height map, gravel stones poke through asphalt edges, and so
  on. Natural layers keep everything they did (overlays, weathering, cured cover, bare patches) where the map leaves
  them. Snow, wetness, puddles and the plant tint come after the blend, so they lie on the surfaces too.
- Where a class is mapped, its weight replaces the rules' weight by that much (w_rules x (1 - class weight) + class
  weights); a mapped natural class forces that layer, the rules keep only what the map leaves.
- `surface_tint_map` (optional, low resolution, sRGB, with `surface_tint_rect`): the ground's colour from above,
  aerial imagery or the dataset's own colour, as OMPV's colour map. The blended albedo is multiplied by tint / the
  blend's own mean colour, so the scans keep their detail and the mean becomes the measured colour; alpha is how much
  of it applies (0 none). Untouched where there is no tint map.
- Defaults from measured values: solar reflectance of new asphalt 0.05, aged 0.15-0.20; new portland cement concrete
  0.40, 0.25 after five years (EPA, "Reducing Urban Heat Islands: Cool Pavements", 2008/2014, Table 2). Defaults:
  asphalt aged 0.12 (between new and five years), concrete aged 0.30, concrete pavers 0.23 (in situ, Karam et al.,
  "Thermal and microclimatic behavior of OASIS schoolyard paving materials", arXiv 2408.08317, 2024, Table 3), gravel
  0.20 (no gravel measurement found; chip seal, an exposed-aggregate surface, is about 0.20 new, EPA Table 2). Porosity
  (the wetness model's darkening and puddle input): dense asphalt is mixed to 4% air voids (AASHTO R 35 Superpave
  design target), so asphalt 0.05, concrete 0.1, pavers 0.15 (sand joints), gravel 0.4 (loose crushed aggregate has
  35-45% voids, ASTM C29 bulk density tests).
- The CPU ground colour contract (`WorldGround.albedo_at`, via `contract_ground_albedo_at`) reads the same map, table
  and tint, so plants' far colour, bounce light and everything else that asks the ground's colour sees the paving.
- `get_surface_class_at(position)`: the class code at a point (the texel's), for game code and for the vegetation.
- Virtual texture: the pages are baked by the same shader code (IN_BAKE_PASS), so the classes and tint are in them; a
  change of map marks the material changed and Landscape3D re-bakes.

The class map also keeps plants off sealed ground: VegetationField3D reads its terrain material's class table, and a
class mapped to a surface slot has a plant share (`surface_plant_share`, per slot) multiplied into every species'
density there. Default 0 on all four: I found no measured weed cover for maintained paving or gravel to take as a
default, so the share is the data's to set (a gravel verge or weedy joints at what the survey shows). Tree pits and verges are classes of
their own in the data.

## Item 2: known plant positions on VegetationField3D

A `PlantSurvey` resource: records of position (x, z), height (m), crown radius (m, 0 unknown) and a kind code, with
`kind_species` mapping each kind to one of the field's species (empty: the kind is the species index). This is the
shape of every open tree inventory (city street-tree registers: species, height, crown diameter, point) and of lidar
individual-tree detection output (lidR `locate_trees` with a local maximum filter: one point a tree, its height, from
`hmin` 2 m by default; crowns from `segment_trees`).

- **Variant by height and form.** Each species' variants are measured once (unit-scale height from the rest AABB's
  top, crown radius from its half-width). A record takes the variant whose height needs the smallest scale change and,
  when the record has a crown radius, whose crown-to-height ratio is nearest the record's (log ratios added); the
  scale is height / the variant's height, uniform, so trees are never stretched. Only living, unmarked variants are
  candidates (no burnt, struck, browsed or flood-marked form): a survey records none of that.
- **Same path as generated plants.** The records join the placement as a point source of their species, like the
  nebkha and colonnade sources: they skip the density, suitability, rock, stem and spacing gates (they are measured)
  but keep removals (`add_plant_removal`), the open-water check, ground height and relief, alignment, crowns (a
  measured crown radius replaces the variant's), streaming, draw blocks, LODs, far trees, canopy maps and the custom
  data. Their rank is 0, so the far thinning keeps them longest. Mound, colonnade and log species take no records.
- **Pattern keeps clear.** All records within a placement's reach go into the footprint grid before any species
  runs, marked known, so every generated plant, of their own species too, keeps its footprint off them.
- **Complete surveys.** `complete` (default true): inside the survey's bounds (`get_bounds()` grown by
  `complete_margin`) no generated plant of a crowned (tree) species is placed, as lidar finds every tree over its
  `min_height`; the understory is still generated. Off for a partial list (a few landmark trees).
- RockField3D known stones: not now; rocks are rarely surveyed one by one (boulder fields come as class polygons).

### Past the streamed trees (23 Dec)

The far trees were counted back out of the canopy map, which only knew the species' site rules, so a surveyed forest
ended at its species' visibility range: a wood across a lake was bare ground. Unreal's World Partition "Instancing"
HLOD layer replaces the placed meshes of a far cell with the same meshes at their lowest level of detail, and its docs
give impostor trees as the use for it. Here likewise:

- Surveyed trees are in the canopy map: each adds its crown's `pi r^2 o / A` to its cell (the measured crown radius,
  else the species' at the record's scale). Inside a complete survey's area the site rules add nothing. The ground's far
  forest band and the shade rules read the same map.
- Surveyed crowns stand side by side (crown segmentation cuts a canopy height model into crowns that do not overlap:
  Silva et al. 2016), so a cell closes by the sum of their shares, not by the Poisson `1 - e^-k` of crowns placed at
  random. Their `k` is raised to the one that gives that sum. On a wooded slope of the Lac de Joux survey, cells with
  90% of their ground under crowns read 0.51 closed before and 0.73 with it (the crowns let some light through).
- A far tile draws each surveyed tree as its species' impostor (the crown hull when path traced) at its own place and
  height, from where its streamed form ends, and generated trees only for the rest of the cell's shade.
- Generated far trees thin with the square of the distance from half the range on, as a density is all they stand for.
  With the surveyed trees thinned so, 2% of the forest was left 1 km out. They stay one by one until a crown is
  0.0008 rad wide (two pixels of 2160 lines at 50 degrees; 5.5 km for a 4.4 m crown), nearer in surveys of more than
  262,144 trees, to bound the instances.
- Far tiles are a quadtree now. They were rings per tile size that overlapped at 400 and 1600 m, where trees were
  drawn by both (generated ones too).

`docs/bench/survey_terrain -- --forest --test`: 4400 trees over 2 km, range 300 m. Every one from 400 m to
2 km has its far tree, none twice, at its surveyed height, and a closed stand reads as closed. `--forest=all` draws all
in full, as the reference.

## Item 3: breaklines in Landscape3D

Polylines with a top and bottom height; the chunk mesher inserts them as constrained edges at the near levels so a
wall, quay or kerb is a vertical face with its own material and matching collision; far levels drop them.

What others do (research, 22 Dec 2026, newest first):

- Unreal Engine 5.8 (2026) adds Mesh Terrain (experimental): a partitioned 3D mesh in place of the heightfield, with a
  Spline Remesh modifier that adds resolution along splines. Its own docs are thin and third-party write-ups call it
  heavier to stream and collide than Landscape. It is the newest shipped sign that a grid alone cannot hold hard
  edges, but it replaces the whole terrain rather than cutting one.
- Malyshau, "Six Ways to Draw Vangers with WebGPU" (arXiv 2608.17390, 2026): of six ways to draw a two-layer height
  field, only the fitted TIN mesh builds explicit walls, and it is also the fastest on every adapter tested; a quarter
  of its vertex insertions go to one slab-edge discontinuity. Explicit wall triangles are the cheap way to draw them.
- Activision, Advances 2023 (Call of Duty): the terrain has no vertical faces; holes are 1-bit cutout maps and walls,
  kerbs and cliffs are separate meshes blended in with height-map skirts. Cities: Skylines II (quays patch 2024)
  builds quays and retaining walls as network meshes over the heightmap. UE Landscape does the same with spline
  meshes plus "deform landscape to spline". So games keep the wall as its own mesh and fit the ground to it.
- GIS: ArcGIS terrain datasets and TINs take hard breaklines (a discontinuity the triangulation must keep as edges,
  z from the line) and soft ones (edges only); a 2.5D TIN cannot hold a truly vertical face, so a wall is two
  constraints a little apart (Kidner et al., Transactions in GIS 4(4), 2000: footprint plus a shrunken inner outline).
  3dfier (Ledoux et al. 2021) adds vertical wall triangles where lifted neighbouring polygons differ in height, and
  moves soft (natural) heights toward hard (man-made) ones, never water.

Chosen design, from these: the mesher keeps the line as constrained edges (hard breakline: z from the line, top on
one side and bottom on the other), and the wall between the two edges is its own triangles with its own material, as
3dfier's walls and the games' separate wall meshes. Grid heights in the one-cell band beside the line move to the
line's side height (3dfier's soft-to-hard stitching), since a surveyed DEM smears a wall over a cell. Far levels draw
the plain grid. Details below are fixed when it is built.

## Item 4: drawn lines

Road paint and slab joints as a distance-field mask sampled in the material: sharp close up from a coarse texture.

What others do (research, 22 Dec 2026, newest first):

- Hlynka and Mould, "Multi-Colour Distance Fields", Graphics Interface 2026: a one-channel field (RelSDF) that stores
  the distance to the nearest line centre scaled by that line's own width, so 1 to 2 texel lines survive a cutoff
  that erases them in a plain SDF. It still rounds sharp corners and shows wavy edges on thin lines; corners are left
  to MSDF.
- Chlumsky, "Shape Decomposition for Multi-channel Distance Fields" (2015) and msdfgen: three channels whose median
  keeps sharp corners under bilinear filtering; Sloup 2018 for its construction.
- Green, "Improved Alpha-Tested Magnification for Vector Textures and Special Effects", SIGGRAPH 2007 (Valve): one
  channel, an alpha test at 0.5 with a smoothstep over the screen-space derivative for antialiasing.
- Games draw road paint as spline decals (Activision, Advances 2023: splined decals for roads), which costs a draw per
  decal and a decal pass; the material route reads one texture in the ground's own shader.

Chosen design: survey markings are vectors (a centre line, a width, a dash pattern), so the engine bakes the field
itself and does not need a general shape decomposition. Each texel stores two signed distances in metres: across the
stroke to its edge, and along it to the nearest dash end. Both are linear over a texel, so bilinear filtering
reproduces them exactly, and max(across, along) is the exact rectangle distance with square corners (the same
reason MSDF's median keeps corners, with two channels because a dash has two pairs of parallel sides). The
material thresholds at 0 with Green's derivative smoothstep. Where two strokes overlap a texel the nearer wins, as
in any SDF bake. To be built after item 3 merges.

## Sources

- Epic Games, World Partition - Hierarchical Level of Detail (Unreal Engine docs, "Instancing" layer type):
  https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-hierarchical-level-of-detail-in-unreal-engine
- Activision, "Large Scale Terrain Rendering in Call of Duty", Advances in Real-Time Rendering, SIGGRAPH 2023.
- Terrain3D control map format, terrain3d.readthedocs.io (2025-2026).
- Epic, Landscape Patch system and PCG docs (UE 5.6-5.7, 2025).
- SideFX, Houdini 21 Heightfield Scatter docs (2025).
- Fuentes, "Designing the Terrain System of Flight Simulator", GDC 2022.
- Ledoux et al., "3dfier: automatic reconstruction of 3D city models", JOSS 6(57), 2021.
- ESA WorldCover 10 m v200 product (2022 map).
- US EPA, "Reducing Urban Heat Islands: Compendium of Strategies, Cool Pavements", Table 2.
- Karam et al., "Thermal and microclimatic behavior of OASIS schoolyard paving materials", arXiv 2408.08317 (2024).
- lidR `locate_trees` / `lmf` reference (hmin default 2 m).
- Mishkinis, "Advanced Terrain Texture Splatting", 2013 (height blending).
- Epic, Mesh Terrain (experimental), Unreal Engine 5.8 release, 2026; Unreal forums "Spline Remesh Modifier for UE 5.8
  Mesh Landscape" (July 2026).
- Malyshau, "Six Ways to Draw Vangers with WebGPU", arXiv 2608.17390, 2026.
- Paradox, Cities: Skylines II "Quays and Piers" patch notes, 2024.
- Esri, ArcGIS terrain dataset surface feature types (hardline, softline) docs.
- Kidner, Ware, Sparkes and Jones, "Multiscale Terrain and Topographic Modelling with the Implicit TIN", Transactions
  in GIS 4(4), 2000.
- Hlynka and Mould, "Multi-Colour Distance Fields", Graphics Interface 2026.
- Chlumsky, "Shape Decomposition for Multi-channel Distance Fields", 2015; msdfgen.
- Green, "Improved Alpha-Tested Magnification for Vector Textures and Special Effects", SIGGRAPH 2007 courses.
