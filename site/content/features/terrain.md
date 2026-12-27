---
title: "Terrain"
weight: 50
group: "Terrain, rock and plants"
summary: "Mountain ranges raised and eroded per seed, with rivers, coasts, lakes, ground material and prints."
share: "terrain-coast-guide.jpg"
---

## Generation

- **Mountain generation** (`TerrainGenerator3D`: `uplift`, `ranges`, `erodibility`, `critical_slope`, `detail_wavelength`, `detail_octaves`, `detail_crest`): raises ranges from an uplift map, Path3D ranges and noise, then erodes them to equilibrium with stream power erosion; branching gullies come from an erosion filter computed per point, so tiles join exactly; on crests gullies keep part of their depth and a ridged noise adds irregular pinnacles; the same for a seed; writes into Terrain3D or a HeightMapShape3D.

  ![Generated mountain range, shaded relief with rivers](media/terrain-generator-map.jpg)

  *Mountain generation: ridges, valleys and the rivers that carved them, from one seed.*

  ![The generated range with erosion detail, raster](media/terrain-detail-wide.jpg)

  *Mountain generation: branching gullies down every slope.*

  ![Close view of the generated peaks, raster and path traced](media/terrain-generator.jpg)

  *Mountain generation up close, raster and path traced.*

  ![Summit crests: a regular comb before, irregular crests now](media/terrain-crest.jpg)

  *Crests: before, a thin regular comb along the summits; now, irregular crests and pinnacles.*

- **World cache** (`world/cache/enabled`, `world/cache/path`): generated terrain and dunes are stored by their inputs and reloaded on the next launch.

- **Live water edits** (`sea_level`, `river_runoff`, `river_month`): changing them after generation rebuilds the ground and its water.
- **Terrain guides** (`TerrainGuide3D`: Raise, Lower, Bar, `apron_slope`): paths drawn under the generator raise ridges, cut valleys and place rock bars, read before erosion. With `guide_preview`, a 4x coarser run follows a guide in the editor as it is drawn.

  ![A generated valley from above, without and with a drawn ridge guide](media/terrain-guide.jpg)

  *Terrain guides: a drawn ridge across the valley floor; the rivers route round it and a pond forms upstream.*

- **Coast and beach guides** (`TerrainGuide3D` Coast: `invert`, `roughness`; Beach): draw a bay, a shore or an island, with a wandering shoreline that rivers run into, and set where its beaches go and how wide.

  ![A bay drawn with a coast guide, beaches round it and mountains behind, raster](media/terrain-coast-guide.jpg)

  *Coast guide: a drawn bay with beaches along its shore.*

- **Touch-ups** (`TerrainBrush3D` under `TerrainGenerator3D`): height brushes reshape the generated ground and lakes and rivers re-solve around them, so a raised dam backs up a lake and a dug hollow holds a pond.

  ![A generated valley from above, then with a dam and a pond brushed in](media/terrain-touchup.jpg)

  *Touch-ups: a dam across the valley backs up a lake, and a dug hollow holds a pond.*

- **Coarse-to-fine erosion** (`coarse_levels`, `refine_steps`): about 3.7 times faster at 4 m cells, with the same relief.

  ![The same range eroded directly and coarse to fine, 8 m cells](media/terrain-coarse-to-fine.jpg)

  *Coarse to fine: the same relief at 8 m cells in a third of the time.*

- **Tile erosion** (`tile_erosion_enabled`): droplet hydraulic and thermal erosion in seamless overlapping tiles.

  ![The same slopes without and with tile erosion](media/terrain-tile-erosion.jpg)

  *Tile erosion: fine branching rills cut into every slope.*

- **Material detail** (`get_detail_shader_code()`): erosion detail below the vertex spacing in the terrain material; path tracing keeps it.

  ![A 4 m terrain mesh alone, then with erosion detail in its material](media/terrain-material-detail.jpg)

  *Material detail: rills finer than the 4 m mesh, drawn by the material.*

- **Rock layers and waterfalls** (`strata_enabled`, `get_waterfalls()`, `cliff_ledge_armour`): hard and soft bands that rivers cut into caprock waterfalls; cliff ledges run long and level along their beds, with gullies notching them only here and there.

  ![Rivers and waterfalls on a layered range, and river long profiles before and after](media/terrain-waterfalls.jpg)

  *Rock layers: rivers step down over the hard bands, leaving waterfalls up to 30 m.*

- **Glacial erosion** (`glacial_enabled`, `glacial_ela`, `glacial_erosion`): ice ages alternate with the rivers and carve troughs, cirques and basins that become lakes. With rock quality varied (`glacial_rock_variation`, `glacial_rock_scale`; 0 is even rock) the ice digs its own basins and bars, so tarns and chains of lakes form with no markers. Glaciers from beyond the map edge flow in with their rivers and carve the main valley's trough and lakes (`glacial_inflow_balance`, m/yr, 0 = off). A coarser ice grid (`glacial_coarse_cell`) is about 3 times faster, with similar but not identical terrain. With `glacial_converged`, the ice settles to a steady state before it carves, conserving mass over cliffs.
- **Valley fill** (`outwash_age`): sediment left after the ice fills glacial troughs to flat floors, while cirque lakes stay open.
- **Moraines** (`moraine_age`, years, 0 = off): debris carried down the last glaciers builds ridges at their margins that dam lakes. Till draws as soil with stones through it, the stones kept above the grass.
- **Ice-worn rock** (`ice_worn_detail`): faces toward the old ice flow are smoothed, faces away are stepped, with striations.
- **Cliff ledges** (`cliff_ledge_spacing`, `cliff_ledge_strength`): rock beds of uneven thickness step faces steeper than 40 degrees into ledges.
- **Scree** (`scree_age`): rock walls shed aprons and cones at their feet, kept out of lakes and river floors. Scree draws as bare blocks; up close, each is an angular stone standing in a bed of gravel and fines.
- **Fallen blocks** (`get_boulders(rect, density)`): blocks shed by cliffs rest below them, the largest furthest out.
- **Rounded knobs** (`TerrainGenerator3D.knob_limit`): lone soft-ground knobs one grid cell wide settle into rounded hummocks instead of sharp cones; knobs by a channel and on hard rock stay as they are.

## From map data

The ground from a heightmap and survey maps instead of a seed. Surveyed trees and shrubs: [Plant surveys]({{< relref "vegetation" >}}#plant-surveys).

- **Imported heightmaps** (`base_height_map`, `base_height_range`): a 16-bit PNG, EXR or RAW from another terrain tool becomes the ground, and rivers, rock and soil, erosion detail and the data maps are worked out on it.
- **Surface class maps** (`TerrainMaterial3D.surface_class_map`, `surface_classes`, `surface_tint_map`; `asphalt_surface`, `paving_surface`, `gravel_surface`, `concrete_surface`): a land cover image sets the ground per pixel, natural layers or sealed surfaces, blended at class edges; unmapped pixels keep the geology rules, and grass and plants keep off sealed ground.
- **Breaklines** (`Landscape3D.breaklines`, `breakline_levels`; `TerrainBreakline`: `top`, `bottom`, `closed`, `material`): quays, kerbs and retaining walls cut the near ground along a sharp edge with a wall in their own material; collision and `get_height` follow the cut.
- **Road markings** (`TerrainMaterial3D.markings`, `marking_texel`; `TerrainMarking`: `width`, `dash`, `dash_offset`, `color`): painted lines and joints on the ground, with sharp edges and square dash ends at any distance, raster and path traced.

## Rivers, coasts and lakes

- **River deposition** (`deposition`): rivers drop sediment where they slow (Yuan et al. 2019), building flat alluvial valley floors; solved exactly per step along the river tree, at about half the earlier cost.

  ![A generated range around a wide flat valley floor that runs down to the beach, raster](media/terrain-deposition.jpg)

  *River deposition: the rivers fill the valley between the ridges with a flat alluvial floor.*

- **Meandering rivers** (`meander_age`, years): bends grow and migrate across flat valley floors; cut-off loops leave oxbows that silt up, and the river water follows the new course. Rivers cut into eroded ground wind in natural bends, each deepening to a pool under its outer bank, and the valley floor along them stays smooth.

  ![A river across a valley floor before and after 3000 years of meandering, raster](media/terrain-meanders.jpg)

  *Meandering rivers: after 3000 years the river winds in loops across the floor.*

- **Rivers fed by rain and snowmelt** (`climate_recipe`, `river_month`): a monthly water balance from the climate sets each river's flow, month by month.

  ![River flow by month in three climates, and snow lying by height](media/terrain-runoff.jpg)

  *Rivers by month: a spring snowmelt flood in cold mountains, winter or summer high water in mild climates.*

- **River network** (`build_river_paths()`): rivers with widths and discharges, made into joined `PhysXRiver3D` paths.
- **River sites** (`get_river_sites(min_area, min_discharge, run)`): position, discharge, catchment, drop and run along every river, for placing lakes and falls.
- **Waterfall records** (`get_waterfalls()`): each fall's type, lip, face profiles, tiers, power, impact speed and plunge pool, for water effects.
- **Plunge pools and gorges** (`plunge_pools`, `gorge_age`, `gorge_rate`): falls of 4 m or more scour a pool that holds water, and lips over hard rock wear back upstream into slot gorges.
- **Spray map** (`terrain_spray_potential`, `get_spray_potential()`, `spray_window`): where fall spray keeps the ground wet, from each fall's power and distance; on large worlds it is stored only near the falls and drawn in a window round the camera.
- **Coast and lakes** (`ocean_edges` or `sea_map`; `lake_count`, `lakes`; `build_water()`): sea with a Dean-profile seabed and beaches; lakes behind natural dams or rock lips that spill as waterfalls; builds the sea and lake surfaces, and rivers end in them.

  ![A generated island map: sea, beaches, rivers and two dammed lakes](media/terrain-coast-map.jpg)

  ![The island, raster and path traced](media/terrain-coast.jpg)

  *Coast and lakes: beaches, a shelving seabed and lakes behind dams, from one seed.*

- **Coastal dunes** (TerrainGenerator3D `dunes_enabled`): beaches feed wind-blown sand inland; marram builds foredunes along the plant line, and blowouts and parabolic dunes open where the cover fails.
- **Sand seas** (TerrainGenerator3D `sand_sea_rect`, `sand_sea_kind`): a desert area fills with wind-built transverse, linear, star or barchan dunes that bank against the hills, thin out at their edges and stop at rivers; each has a long gentle windward slope and a steep slip face at the angle of repose. Older sand is redder, coarse interdune flats darker and slip faces paler (TerrainMaterial3D `sand_dune_tone`, GroundSurface3D `dune_tone`).

  ![A desert sand sea at low sun, raster](media/terrain-sand-sea.jpg)

  *Sand seas: dunes with scalloped brinks and sharp slip faces, rippled sand on the windward slopes.*

## Maps

- **Geology maps** (`terrain_geology()` in shaders): soil, bare rock and scree from the erosion run.

  ![Geology map with soil, rock, scree and rivers, and the range path traced and coloured from it](media/terrain-geology.jpg)

  *Geology: soil green, bare rock grey, scree ochre, rivers blue; the shader colours the range from the map.*

- **Climate maps** (`TerrainDataMap3D.bake_climate()`, `ClimateRecipe`): temperature, orographic rain and rain shadows, snow share, aridity, winter and annual sunlight with terrain shadows, and wind exposure.

  ![Climate maps of a range: temperature, precipitation, winter sun, snow share](media/terrain-climate.jpg)

  *Climate maps: cold high ridges, rain over the range, shaded faces in winter, snow on the high crest.*

- **Terrain data maps** (`TerrainDataMap3D`): bakes slope, curvature, water flow, wetness, water depth and distance to water around a point, for placing plants and for materials; a 512 map bakes once in about 0.2 s.

  ![Slope, curvature, flow, wetness and distance-to-water maps of a valley, and the valley coloured from them](media/terrain-data-maps.jpg)

  *Terrain data maps: the stream bed, wet ground and banks come from the maps alone.*

## Ground

Prints, ruts, mud, frozen ground and sand: [Prints, mud and sand]({{< relref "ground" >}}).

- **Ground material** (`TerrainMaterial3D`, `use_generator()`, `face_multiplanar`): rock, scree, soil, alluvium and sand from the generator's geology, height-blended, steep faces textured on tilted planes in eight directions so scans don't stretch, erosion detail, wetness and snow; layer textures are hex-tiled (Mikkelsen 2022), so no tiling repeat shows, and scanned textures can serve as detail around the geology's own colours (`TerrainMaterialLayer.detail_only`), on every layer and overlay from one manifest (`load_scan_set()`); faces past the angle of repose draw as rock, and rock keeps its large-scale structure at range. In dry climates the ground breaks into patches of bare soil and plant cover by the year's rain, and that cover cures to straw in the dry season and greens again in the wet one, by the weather's soil moisture (`climate_bare_soil`, `cured_cover_color`). Rock faces weather by aspect, with lichen rosettes in colonies, moss on shaded ledges and seep stripes down gullies (`tm_face_weathering`, `tm_latitude`); in dry climates old faces take desert varnish, black curtains hanging from their lips and orange-brown low over the foot (`tm_varnish`).

  ![A generated range with its ground material under the cloud layer: rock, scree, soil, forest and a sand beach, raster vs path traced](media/terrain-ground.jpg)

- **Ground material on Compatibility**: fits the texture units OpenGL ES 3.0 guarantees; the layers, climate, geology and cliffs draw, and the other ground systems compile out on that renderer only.

  *Ground material: rock on crests and cliffs, grass and soil on the slopes, a sand beach at the coast, all from the generator's geology.*

  ![A sunlit rock face under a clear sky, lichen colonies and seep stripes down its gullies, raster](media/terrain-face-weathering.jpg)

  *Face weathering: grey and yellow lichen colonies on a sunlit face, dark seep stripes down its gullies.*

  ![Ground running down to a beach, left under even turf, right bare soil with scattered patches of cover, raster](media/terrain-bare-soil.jpg)

  *Bare soil by climate: the same ground above a beach, even turf on the left, bare soil with patches of cover on the right.*

  ![The same bare rock slope at 2 m without and with scanned detail, raster](media/terrain-ground-scan.jpg)

  *A bare slope at 2 m, left without scans, right with scanned joints, fractures and grit.*

- **Ground page cache** (`rendering/terrain/virtual_texture/enabled`, `cache_pages`, `page_shader`, `page_shader_split`, `next_coarser`, `patch_pages`, `always_pages`, `steady_bake_budget`): the ground material is baked into pages around the camera once and read back each frame, on Forward+ and Mobile, with the bake's pipelines compiled ahead so the first bake never holds up a frame. Ground whose pages are all held draws with a smaller shader; a page still missing shows the next coarser one meanwhile. The ground drawn round a character reads the pages too, wherever nothing has marked it. With `always_pages` no ground runs the full material: stones, prints, mud and water are drawn on top of the pages, for path tracing's camera rays too. A walking camera bakes a few pages a frame, those that show the longest first.

- **Ground pages by view** (`rendering/terrain/virtual_texture/feedback`): on Forward+, Mobile and path traced, the ground seen each frame names the pages it reads, and those pages load first; ground seen in a mirror or through water asks for its own.

- **Far sun shadows** (`TerrainMaterial3D.far_shadow_start`, `TerrainGenerator3D.sun_shadow_window`): past the shadow maps' reach, ridges cast the low sun's shadow across distant terrain in raster, kept sharp in a window round the camera on large worlds.

- **Sky occlusion** (`TerrainGenerator3D.sky_occlusion`, `TerrainMaterial3D.sky_occlusion`): raster ground is lit only by the sky its hills leave open, from a horizon bake and the live sky, matching path tracing at dusk. Faces turned to the ground take the light the ground reflects, sky and sun, by its own colour or its snow.

- **Rock detail** (`rock_detail_enabled`): steep rock shows bedding planes and breaks into irregular jointed blocks, and scree and till show loose stones that stand out of the gravel in parallax with their own shadows, also path traced; no textures and no stretching on any face.

- **Solifluction lobes** (`TerrainGenerator3D.solifluction_lobes`): on cold, wet slopes creeping soil forms tongues in trains, each ending in a steep, stone-banked front.
- **Terracettes** (`Landscape3D.terracette_relief`): grazed slopes step into terracettes, with level treads and short risers.
- **Cliff relief** (Landscape3D `cliff_relief`, metres, 0.6 m by default): steep faces near the camera are refined without cracks and displaced into real bed ledges and joint blocks, path traced too. In raster, ledges shadow each other per pixel where the shadow map is too coarse (TerrainMaterial3D `cliff_self_shadow`).

  ![A cliff face in raking sun, smooth and with cliff relief, raster](media/terrain-cliff-relief.jpg)

  *Cliff relief: ledges and joint steps cast shadows across the face.*

- **Far blend** (TerrainMaterial3D `far_blend_enabled`, `far_start`, `far_fade`): far ground takes the colour of the plant cover map. With `far_start_from_vegetation` the blend starts where the streamed plants end, else at `far_start`.

- **Landscape3D** (`source`, `spacing`, `lod_error`): heightfield ground from a TerrainGenerator3D or a height image, as chunk meshes with crack-free LODs and one BLAS per chunk level, so nothing rebuilds while the camera moves. Heights stream in coarse first and chunk meshes build on worker threads (`stream_heights`); baked heights load 4 km at 1 m in under a second.

  ![A valley drawn by Landscape3D at 1 m spacing, raster vs path traced](media/landscape3d.jpg)

  *Landscape3D: a 1 m heightfield with sharp ridges and a narrow valley floor, the same in raster and path tracing.*

- **Landscape3D collision** (`collision_enabled`, `collision_radius`, `collision_target`): full-detail heightfield tiles follow the player and match the drawn triangles.
- **Collision on drawn relief** (`Landscape3D.collision_relief`, `collision_relief_radius`): near the player, ground collision follows the drawn ledges, slumps and grazing steps, so feet and wheels stand on them.

- **Terrain deformation** (`TerrainDeformer3D`, `TerrainBrush3D`): non-destructive height brushes (rivers, craters, plots) over Terrain3D or a height map; moving a brush restores the ground.
- **Run-time edits** (`Landscape3D.edit_heights`, `add_crater`, `clear_edits`, `height_edits`): craters and trenches cut into the drawn ground while the game runs and are saved with the scene; collision, paths, rocks and plants follow. A crater takes the bowl, lip and ejecta of a surface burst, with turned soil and scorch on the ground.

  ![A fresh crater in a lawn, raster vs path traced](media/terrain-crater.jpg)

- **Edits other systems follow** (`WorldGround.ground_edited`): snow, weather, ground puddles, lakes and rivers read again only the edited area. Snow over a crater is thrown out or buried, a crater on a stream fills to its sill, and drifts fill the bowl over later storms.
