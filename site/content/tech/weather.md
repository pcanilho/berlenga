---
title: "Weather and clouds"
weight: 3
url: "/tech/weather/"
area: {t: "Weather and water", u: "weather-and-water/"}
lead: "One weather state drives the sky, clouds, wind, rain, snow and wet ground, the same in raster and path tracing."
hero:
  img: "sky-clouds.jpg"
  alt: "Cumulus over grassland and mountains"
  cap: "Cumulus over grassland, shaped by the weather map."
how:
  - "A weather map round the camera holds wind, cloud cover, rain, wetness and the season. Every shader and system reads it, so clouds, puddles, plants, snow and fire agree with each other."
  - "Volumetric clouds are shaped from the map's cover, cloud type and storms in the Nubis style: cumulus on flat bases in mixed sizes, forming, clearing and reshaping as they drift."
  - "Clouds draw part of their pixels each frame and reproject the rest at full resolution. Their shadow is baked into the sun's projector, so raster and path tracing see the same shade."
  - "Wind slows near the ground, gusts follow a measured turbulence spectrum, and the terrain speeds it over crests, calms it in lees and turns it along valleys."
  - "The sky is a multiple-scattering atmosphere lit by a sun and moon placed from date, time and place."
settings:
  - {k: "Weather", v: "`WeatherMap3D`"}
  - {k: "Sky", v: "`WeatherSkyMaterial`, `SkyClock`"}
  - {k: "Clouds", v: "`cloud_evolution`, `cloud_reprojection`"}
  - {k: "Wind", v: "`terrain_wind_enabled`"}
sources:
  - "Schneider, *The Real-time Volumetric Cloudscapes of Horizon Zero Dawn*, SIGGRAPH Advances 2015, and *Nubis*, SIGGRAPH Advances 2017"
  - "Schneider, *The Real-Time Volumetric Superstorms of Horizon Forbidden West*, GDC 2023"
  - "Hillaire, *Physically Based Sky, Atmosphere and Cloud Rendering in Frostbite*, SIGGRAPH 2016"
  - "Hillaire, *A Scalable and Production Ready Sky and Atmosphere Rendering Technique*, EGSR 2020"
  - "IEC 61400-1 Annex B, Kaimal turbulence"
  - "Meeus, *Astronomical Algorithms*, 2nd ed., 1998"
links:
  - {t: "Weather", u: "features/weather/"}
  - {t: "Sky and clouds", u: "features/sky-and-clouds/"}
---
