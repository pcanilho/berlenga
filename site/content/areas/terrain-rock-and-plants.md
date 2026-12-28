---
title: "Terrain, rock and plants"
weight: 2
url: "/terrain-rock-and-plants/"
group: "Terrain, rock and plants"
lead: "Ground, stone and vegetation generated from geology, climate and plant data, the same for a given seed."
spec:
  - {k: "Nodes", v: "`TerrainGenerator3D`, `RockField3D`, `VegetationField3D`"}
  - {k: "Catalogues", v: "[Plant species](../features/plant-species/), [Rock types](../features/rock-types/), [Habitats](../features/habitats/)"}
  - {k: "Editor", v: "Generate, sculpt, paint masks, draw rivers"}
  - {k: "When absent", v: "Nothing changes in your scene"}
open:
  - {img: "home-loop.jpg", video: "home-loop.mp4", x: 30, alt: "A mountain range above a valley of grassland and trees"}
  - {img: "rocks-sea-cave.jpg", x: 50, alt: "A sea cave opening onto surf"}
  - {img: "trees-roots.jpg", x: 45, alt: "Mossy roots of an old tree among fallen leaves"}
rows:
  - t: "Mountain generation"
    img: "terrain-geology.jpg"
    alt: "Geology map with soil, rock, scree and rivers, and the range path traced and coloured from it"
    text: "Ranges are raised from an uplift map, drawn ranges and noise, then eroded by rivers to a steady shape."
    set: "`TerrainGenerator3D`"
    links: [{t: "Terrain", u: "features/terrain/#mountain-generation"}]
  - t: "Meandering rivers"
    img: "terrain-meanders.jpg"
    alt: "A valley floor before and after meanders form"
    text: "Bends grow and migrate across flat valley floors. Cut-off loops leave oxbows that silt up."
    set: "`TerrainGenerator3D.meander_age`"
    links: [{t: "Terrain", u: "features/terrain/#meandering-rivers"}]
  - t: "Rock by rock type"
    img: "rocks-cliff-kit.jpg"
    alt: "A steep face before and after it is built of rock pillars"
    text: "Stones break along their rock type's joints and weather their own way. Cliffs are built of joint-bounded pillars."
    set: "`RockGenerator.rock_type`, `RockField3D.cliff_kit`"
    links: [{t: "Rocks", u: "features/rocks/#cliff-pillars"}, {t: "Rock types", u: "features/rock-types/"}]
  - t: "Plants placed by habitat"
    img: "tall-meadow.jpg"
    cut: true
    alt: "A tall meadow of mixed grasses and flowers"
    text: "Species are placed by slope, wetness, soil, climate and distance to water, the same for a given seed."
    set: "`VegetationField3D`, `Biome`, `PlantSpecies`"
    links: [{t: "Vegetation", u: "features/vegetation/#plant-placement"}, {t: "Habitats", u: "features/habitats/"}]
  - t: "Trees that grow"
    img: "trees-seasons.jpg"
    alt: "The same trees in July and November"
    text: "Trees grow bud by bud, competing for light. Leaves turn and fall with the season."
    set: "`TreeGenerator.preset`"
    links: [{t: "Trees", u: "features/trees/#tree-generator"}, {t: "Plant species", u: "features/plant-species/"}]
setup:
  - "Add a `TerrainGenerator3D` and press Generate."
  - "Add a `Landscape3D` to draw it, then a `RockField3D` and a `VegetationField3D` pointed at the same terrain."
  - "Pick species and rock types in the inspector; each catalogue page lists what is available."
---
