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
