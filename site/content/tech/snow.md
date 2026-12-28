---
title: "Snow"
weight: 5
url: "/tech/snow/"
area: {t: "Weather and water", u: "weather-and-water/"}
lead: "A snowpack that falls, settles, melts, slides and drifts with the weather, and takes prints, ruts and crusts."
pic: true
hero:
  img: "snow-stone-relief.jpg"
  alt: "Flat stones standing out of lying snow, with melt hollows and drifts around them"
  cap: "Stones in snow with melt moats and lee drifts. Raster."
how:
  - "The snowpack is built from the weather map: snow falls when the air is cold enough at that height, settles, melts by a temperature-index model with the sun's direct light, and slides off steep slopes."
  - "Wind scours windward shoulders and crests and fills the lee with wind-packed snow, drifts in behind rocks, walls and vehicles, and streams spindrift off sharp crests."
  - "A climate bake lays a whole winter over the terrain, with snow lines, shaded faces that keep their snow and loaded lee slopes, and the live cover carries it on with the weather."
  - "Boots and wheels press prints and ruts by the snow's bearing strength. Thawed surfaces refreeze into crusts that break into plates, and spring snow rots into slush."
settings:
  - {k: "Node", v: "`SnowCover3D`"}
  - {k: "Climate", v: "`SnowClimate`, `climate_map`"}
  - {k: "Wind", v: "`wind_transport_enabled`, `spindrift_enabled`"}
  - {k: "Surface", v: "`SnowSurface3D`, `crust_enabled`"}
sources:
  - "Hock, *A Distributed Temperature-Index Ice- and Snowmelt Model Including Potential Direct Solar Radiation*, J. Glaciology 45, 1999"
  - "Bernhardt, Schulz, *SnowSlide*, GRL 37, 2010"
  - "Winstral, Elder, Davis, *Spatial Snow Modeling of Wind-Redistributed Snow Using Terrain-Based Parameters*, J. Hydrometeorology 3, 2002"
  - "Liston, Sturm, *A Snow-Transport Model for Complex Terrain*, J. Glaciology 44, 1998"
  - "Jennings et al., *Spatial Variation of the Rain-Snow Temperature Threshold*, Nature Communications 9, 2018"
  - "Bekker, *Introduction to Terrain-Vehicle Systems*, 1969"
  - "Fearing, *Computer Modelling of Fallen Snow*, SIGGRAPH 2000"
links:
  - {t: "Snow", u: "features/snow/"}
---
