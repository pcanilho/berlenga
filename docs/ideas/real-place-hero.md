# A real place built from open survey data (site hero)

Paulo, 22 Dec: terrain and procedural systems driven by real map data should be a hero feature on the site, using
Lausanne or another real place once its quality is confirmed against the real thing. This note picks the place, the
data and the steps, and says how the frames are checked before anything is claimed.

## Place: Quais d'Ouchy, Lausanne

About 1 km of lakeshore promenade on land reclaimed from Lake Geneva: a quay wall down to the water, a 10 m road with
sidewalks and a promenade, a long row of lime trees, parks (Élysée, Denantou) and the Alps across the lake
(lausanne.ch, Quais d'Ouchy). It uses every survey input the engine now takes in one view: a surface class map
(asphalt, paving, gravel, lawn), road markings, breaklines (quay wall, kerbs, steps), known plants (the lime row) and
water. Lime is one of the tree generator's species. Cedars and sequoias stand in the parks too; the generator has
neither, so the frame keeps them out until the trees thread adds them (no stand-ins in a site frame).

## Data (all Swiss federal open data, "free use for all purposes", commercial use allowed, source mandatory)

All from swisstopo through data.geo.admin.ch (STAC API, reachable from the cloud; tiles 2537/2538-1150/1151 checked
22 Dec). Credit line: "Federal Office of Topography swisstopo" (or "©swisstopo"), per swisstopo's OGD terms.

| Input | Dataset | Use |
| --- | --- | --- |
| Ground heights | swissALTI3D 0.5 m (2019 and 2021 tiles) | `Landscape3D.height_image`, 0.5 m spacing |
| Lake bed | swissBATHY3D, Lac Léman | the lake floor under the water surface |
| Points with classes | swissSURFACE3D lidar (2019, LAS) | canopy heights for the plant survey; wall tops and feet |
| Orthophoto | SWISSIMAGE 10 cm (2020) | class map checks; where paint and joints run |
| Vectors | swissTLM3D (roads with width class, land cover, walls, single trees) | class map, breaklines, survey positions |
| Buildings | swissBUILDINGS3D 3.0 | roofs and walls behind the promenade (geometry, not textured) |
| Far mountains | Copernicus DEM GLO-30 (the French shore and Alps are outside Swiss data) | far ring only; its own credit line |

Not used: the Vaud cantonal cadastre (paid, not open) and OpenStreetMap (ODbL, not CC0/CC BY as the project's asset
rule asks). Road paint is in no open dataset: it is drawn from the Swiss marking standard (VSS SN 640 850) along the
swissTLM3D road axes and checked against SWISSIMAGE, where 10 cm pixels show the lines.

## Steps

1. Importer `tools/survey/swisstopo_import.py`: fetch the tiles for a bounding box, write the engine inputs (height
   EXR, class map PNG with its code table, `PlantSurvey` records, breakline and marking resources) and a scene that
   wires them. Heights in metres above the lake (372.0 m) so the water sits at 0.
2. Plant survey: tree tops from the lidar canopy (local maxima, 2 m minimum as in lidR's lmf), matched to swissTLM3D
   single trees; species lime on the promenade row.
3. Breaklines: the quay wall from swissTLM3D walls, top and foot heights from the lidar (ground class) either side.
4. A bench `docs/bench/real_place` with `--test` (heights at surveyed points within the data's stated accuracy, class
   map agrees with SWISSIMAGE at sample points, wall height) and `--out` (raster and path-traced pair, 1920x1080).
5. Photo check before any claim: the same view as a published photo of the quay (Wikimedia Commons, CC BY-SA, used
   only for comparison, not published) side by side with the frame; tree spacing and height, wall height, road width,
   paving layout and the Alps' skyline must match. Differences are listed, not hidden.
6. The 4090 pair (raster and PT, 100% crop check), then the site lines and media through the docs thread, with the
   swisstopo credit in the README References.

A loop (a slow walk along the promenade) comes after the still passes.

## Built (22 Dec)

`tools/survey/swisstopo_import.py --bbox E0,N0,E1,N1 --raw DIR --out DIR --bathy lacleman` fetches everything at run
time (nothing binary in the repository) and writes `heights.r32`, `classes.png`, `ortho.png` and `place.json`.
`docs/bench/real_place` loads them (`--data=DIR --test`, `--out=` raster and PT pair). For the east quay
(2538100,1150800,2538612,1151056):

- Heights: swissALTI3D, with the lake bed from swissBATHY3D (2 m grid, bilinear) under the flat lake surface, which
  swissALTI3D holds at 372.13 m. Down to 3.9 m deep inside the box.
- Trees: 697 tops from the lidar canopy (lmf with Popescu and Wynne's deciduous crown-width window). Leaf type comes
  from leaf-off penetration: swissSURFACE3D was flown about 5 April 2025 (the points' GPS time), before limes leaf out,
  so a bare broadleaf crown lets most last returns reach the ground and an evergreen one does not (Kim et al. 2009,
  Remote Sens. Environ. 113:1575). At least 60% ground: deciduous (330 trees); under 30%: evergreen (211); between:
  unsure. The avenue rows come out deciduous all along, as the city's "long row of limes" says. Only deciduous trees
  are placed, as lime; the rest are left out, and the hero view keeps them out of frame.
- Roads: swissTLM3D carriageways only ("6m Road" class and wider), widths measured across each axis on the photo.
- Paint: white and yellow parts of the 10 cm photo on the carriageway, thinned to centre lines; 0.08-0.6 m wide and at
  least 1 m long (VSS SN 640 850 line widths), which drops pale riprap stones and pedestrians.
- Breaklines: chains of samples steeper than 39 degrees, away from buildings and off the lake bed, traced along each
  skeleton's longest path, kept only where they have a wall's shape. Walls are mapped from lidar as edges on a terrain
  model with the ground's own slope taken out, then sorted by shape (Iglseder et al. 2026, Landscape Ecology 41, dry
  stone walls of the Wachau). Here: a step of at least 0.6 m beyond the slope either side, most of it (0.62) within
  1 m, and a top edge smooth to 0.28 m over 20 m stretches. The first version kept every steep chain, so at Lac de Joux slopes and cliffs
  stood as concrete walls: 422 lines, 15.0 km. The rule keeps 53, 1.4 km, along the railway, roads, tracks and houses;
  in the two parts compared with the 1:10,000 national map it keeps none of the cliffs drawn there. It can miss a wall
  whose face the 0.5 m grid has smeared into a bank, and it still takes an even, upright rock face for one. Data
  imported with the first version keeps its 422 lines until it is imported again.
- Lawn: GrassField3D on the grass class only (sealed classes carry no plants), mown 4-10 cm.

Open at Ouchy: species beyond lime (cedar, sequoia: the trees thread), swissBUILDINGS3D, the far ring (Copernicus DEM),
and the photo check.

## Photo check at Ouchy, and the move to Lac de Joux (22 Dec)

Two lausanne.ch photos of the quay (used for comparison only) show the lakeside promenade lined with plane trees
(Platanus x hispanica), not limes, a concrete parapet with benches and lamps along the water, and the Chablais Alps
across the lake. None of the three is in the engine yet, so an Ouchy frame would need stand-ins. They are filed for
their owners (trees, props, far terrain), and Ouchy waits for them.

The first hero is the south-east shore of Lac de Joux (Vaud Jura, 1004 m), where every surface and species already
exists: lake, a willow and alder belt, meadows and hay fields, a road with yellow cycle-lane and white centre dashes,
and spruce, fir and beech forest.

    swisstopo_import.py --bbox 2512300,1165500,2513324,1166268 --lake 1004 --bathy lacdejoux --species jura --mix

- Leaf type per tree: FOEN's forest mix rate (NFI, 10 m, Sentinel-1/2; data.geo.admin.ch,
  ch.bafu.landesforstinventar-waldmischungsgrad, the share of deciduous crowns) sets each stand's mix. Within each 50 m
  block, the crowns with the highest green chromaticity G / (R + G + B) in the 2023 photo take the deciduous places.
  Chromaticity, unlike excess green, does not rise on a sunlit edge. Outside stands it splits alone at 0.384, midway
  between the lakeside belt (median 0.395) and the forest (median 0.373). The leaf-off lidar test is used only when the
  lidar was flown December to April; here it was flown 14 November 2024.
- Species within a leaf type: Swiss NFI stem numbers for the Jura production region (lfi.ch result tables; NFI1 is the
  newest open table found with stems by species per region): spruce 21.7, fir 17.6, pine 2.7, larch 0.3 million;
  beech 31.1 (plus other broadleaves 6.0), maple 5.6, ash 4.0, oak 3.3 million. Broadleaves within 25 m of the
  water are the lakeside softwood and alder-ash species (Delarze et al. 2015), in equal shares.
- Form: a tree in a mapped stand grows whichever form, stand-grown or open-grown, is nearer its surveyed crown in width
  for its height; the rest are open-grown. The lidar finds the trees that reach the top of the canopy (about 100 to 125
  a hectare here), and those have the wide crowns. On the shore square kilometre (east 2512, north 1166) stand-grown
  forms for all of them cover 22% of the canopy the lidar measured, open-grown ones 58%, and the surveyed crowns
  themselves 76%. The smaller trees under and between them stay out.
- Not used, by licence: the 2026 national species-share map (Zenodo, CC BY-NC) and the EnviDat 10 m dominant-species
  map (CC BY-SA).

Result: 2,380 trees (942 spruce, 746 fir, 121 pine, 9 larch, 241 beech, 112 ash, 84 willow, 66 alder, 34 maple, 25 oak),
the lake bed to 23 m, the road at its swissTLM3D width class (6 m), and 118 white and 341 yellow paint strokes, checked
stroke by stroke on the 10 cm photo.

## The backdrop: the ground out to the skyline (23 Dec)

From the forest edge above the hay fields (LV95 2512800, 1165688, 28 m over the lake) the view runs across the lake to the
Risoud ridge. A 2 km box ends just behind the far shore, which then reads as an island on an open sea.
`tools/survey/swisstopo_backdrop.py` adds the surround at 2 m:

    swisstopo_backdrop.py --place DATA --bbox 2506000,1164000,2515000,1172000 --raw RAW --lake 1004

- Ground: swissALTI3D 2 m. Under the place's own box it sinks 2 m, over a 40 m band inside the edge, so the 0.5 m ground
  is the one drawn (a terrain inset).
- Trees: the import's own rule (local maxima in Popescu and Wynne's 2004 window) on a canopy height model made of
  swissSURFACE3D Raster minus swissALTI3D, both 0.5 m, instead of the point cloud. That raster has no classes, so
  outside FOEN's mapped forest only crowns the photo shows green are kept. Leaf type is a draw per tree from the stand's
  deciduous share. 348,358 trees over 72 km2, less 18% with no data beyond the French border.
- Crown radius (both importers): Silva et al. 2016 (Can. J. Remote Sens. 42:554; lidR's silva2016 defaults). Each canopy
  cell goes to its nearest top within 0.6 of that tree's height and above 0.3 of it. The first version walked out from
  each top until the canopy fell to half its height, which in a closed stand runs on into the neighbours. On a wooded
  test tile the crowns now cover 0.23 km2 of 0.25 km2 of canopy.
- Skyline: on 15 bearings across the frame the highest sight line meets Swiss ground 1.7 to 5.5 km away. Ground past the
  border would have to stand 1,261 to 1,535 m high, depending on the bearing, to show over it. French heights were not
  checked.

## The light (23 Dec)

The first frames had a sun typed in by hand, 40 degrees up in the north-east, where it never stands in Switzerland, and
a plain gradient for a sky. `_light()` in the bench now takes both from the place:

- Sun: `SkyClock` (Meeus) at the box's own latitude and longitude, from its LV95 centre by swisstopo's approximate
  formulas. On 1 July at 09:30 it stands 35.5 degrees up at azimuth 93, from the right and a little behind this view, so
  the far shore and the hay rows are lit across. Exposed as an incident meter would.
- Sky: `WeatherMap3D` and `WeatherSkyMaterial`, fair-weather cumulus over 0.3 of the sky (2 to 3 oktas). The map puts
  the base at the air's condensation level, 125 m per degree between temperature and dew point (Lawrence 2005, Bull. Am.
  Meteorol. Soc. 86:225): 997 m over the lake for 17 C at 60% humidity. `cloud_base_height` stays at its default: it is
  the base in the default air, so a base worked out for this air and set there counts the dryness twice (472 m). The
  temperature, humidity and cover are chosen for a fair morning, not measured.
- Clouds: every pixel drawn each frame (`cloud_reprojection` off). With it on, near cumulus smeared and kept a dotted
  fringe after 160 frames, at 1/60 s a frame too, and were nearly clean with the weather frozen: the clear sky beside a
  cloud stood still while the cloud moved into it. Fixed in the sky by #807; the switch can go once that is in.

Open:

- Far trees: the bench streams whole trees within 300 m and leaves the rest to the field's far trees, which stand at the
  surveyed places (PR 695, 353,000 in this view). Thin crowns used to vanish there; with the fix on main the hills are
  closed forest, with the surveyed clearing, its houses and the limestone cliff showing.
- Buildings: `swisstopo_buildings.py` brings in swissBUILDINGS3D 2.0 (1,724 in the backdrop box, roofs coloured from the
  photo, walls one plain render because the photo does not show them). About 30 stand on the far shore in this view.
- Against ground-level photos of the shore (torpille.ch, Les Bioux and L'Abbaye, August 2023; comparison only): the beach
  is pale limestone shingle (`--shingle` now makes the bed gravel to 1 m deep; EAWAG's 2013 habitat map of the lake also
  lists pebble), houses and a clearing stand on the far shore, and birch grows in the shore wood (now in its mix; its
  share is not measured).

On the software Vulkan driver a scene with thousands of trees reaches Linux's limit on memory mappings and dies inside
the driver (signal 11). `sysctl -w vm.max_map_count=1048576` lets it run.
