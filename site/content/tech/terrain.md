---
title: "Terrain generation"
weight: 2
url: "/tech/terrain/"
area: {t: "Terrain, rock and plants", u: "terrain-rock-and-plants/"}
lead: "Mountain ranges, valleys, rivers, lakes and coasts raised from geology and worn down by erosion, the same for a given seed."
hero:
  video: "home-loop.mp4"
  poster: "home-loop.jpg"
  alt: "A generated mountain valley with a meadow and trees under drifting clouds"
  cap: "A generated valley in a world 4 by 5 km, under a moving sky. Raster."
how:
  - "Ranges rise from an uplift map, drawn ranges and noise, and rivers cut them down by the stream power law until uplift and erosion balance. Each step is solved implicitly over the whole drainage network, so large maps settle quickly."
  - "An erosion filter adds branching gullies finer than the solver's grid, and the terrain material carries that detail below the vertex spacing, under path tracing too."
  - "Hard and soft rock bands give caprock waterfalls and level ledges. Ice ages carve troughs, cirques and lake basins, and moraines dam lakes at the old ice margins."
  - "Depressions fill and spill into lakes, rivers meander across flat floors and leave oxbows, and coasts get beaches shaped toward their equilibrium profile."
  - "Guides drawn under the generator raise ridges, cut valleys and shape coasts before erosion runs. Brushes touch up the result, and lakes and rivers re-solve around each edit."
settings:
  - {k: "Node", v: "`TerrainGenerator3D`"}
  - {k: "Guides", v: "`TerrainGuide3D`, `TerrainBrush3D`"}
  - {k: "Rock", v: "`strata_enabled`, `glacial_enabled`"}
  - {k: "Rivers", v: "`meander_age`, `river_runoff`"}
sources:
  - "Cordonnier et al., *Large Scale Terrain Generation from Tectonic Uplift and Fluvial Erosion*, Computer Graphics Forum 35, 2016"
  - "Braun, Willett, *A Very Efficient O(n), Implicit and Parallel Method to Solve the Stream Power Equation*, Geomorphology 180, 2013"
  - "Schott et al., *Large-scale Terrain Authoring through Interactive Erosion Simulation*, ACM TOG 42, 2023"
  - "Tzathas et al., *Physically-based Analytical Erosion for Fast Terrain Generation*, Computer Graphics Forum 43, 2024"
  - "Cordonnier et al., *Forming Terrains by Glacial Erosion*, SIGGRAPH 2023"
  - "Barnes, Lehman, Mulla, *Priority-Flood*, Computers and Geosciences 62, 2014"
  - "Dean, *Equilibrium Beach Profiles: Characteristics and Applications*, J. Coastal Research 7, 1991"
links:
  - {t: "Terrain", u: "features/terrain/"}
  - {t: "Rivers", u: "features/rivers/"}
---
