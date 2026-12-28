---
title: "Weather and water"
weight: 3
url: "/weather-and-water/"
group: "Weather and water"
lead: "One weather map holds wind, cloud, rain, wetness and season round the camera. Sky, plants, snow, water, ground and fire all read it."
spec:
  - {k: "Node", v: "`WeatherMap3D`"}
  - {k: "Read by", v: "Every shader, raster and path traced"}
  - {k: "Season", v: "From the date and the climate"}
  - {k: "When absent", v: "Nothing changes in your scene"}
open:
  - {img: "sky-clouds.jpg", x: 60, alt: "Cumulus over grassland and mountains"}
  - {img: "shore-surf.jpg", x: 50, alt: "Surf breaking in sections onto a sandy beach"}
  - {img: "snow-rut-walls.jpg", x: 60, alt: "A deep rut through snow"}
rows:
  - t: "Weather map"
    img: "weather-map.jpg"
    alt: "Weather map fields round a storm: cloud cover, rain, wind and wetness"
    text: "One weather state round the camera: wind, cloud cover, rain, wetness and puddles."
    set: "`WeatherMap3D`"
    links: [{t: "Weather", u: "features/weather/#weather-map"}]
  - t: "Wet ground and puddles"
    img: "weather-wet.jpg"
    alt: "A beach dry and after rain: darker sand, puddles and a sheen"
    text: "Surfaces fill with rain and dry by evaporation, faster in sun than in shade."
    set: "`WeatherMap3D.surface_storage`"
    links: [{t: "Weather", u: "features/weather/#wet-surfaces-and-puddles"}]
  - t: "Clouds"
    img: "sky-clouds.jpg"
    cut: true
    alt: "Cumulus over grassland and mountains"
    text: "Cloud cover, type and storms come from the weather map, in raster and path traced."
    set: "`WeatherSkyMaterial`"
    links: [{t: "Sky and clouds", u: "features/sky-and-clouds/#cloud-layer"}]
  - t: "Snow cover"
    img: "snow-mountain.jpg"
    alt: "A mountain with snow, raster and path traced"
    text: "Snow falls, settles, melts, slides off steep slopes and drifts in the wind."
    set: "`SnowCover3D`"
    links: [{t: "Snow", u: "features/snow/#snow-cover"}]
  - t: "Open sea"
    img: "ocean-swell.jpg"
    cut: true
    alt: "Deep open sea under overcast sky"
    text: "Long swell under wind chop, with whitecaps that follow the wind speed."
    set: "`PhysXWaterSurface3D.wave_cascades`"
    links: [{t: "Water", u: "features/water/#ocean-swell"}]
  - t: "Seasons"
    img: "grass-drought.jpg"
    alt: "The same meadow in July, a normal year and a summer drought"
    text: "Grass browns in drought and hard cold, and stays green in a mild winter."
    set: "`GrassField3D.season_source`"
    links: [{t: "Vegetation", u: "features/vegetation/#seasonal-grass"}]
setup:
  - "Add a `WeatherMap3D` to the scene."
  - "Set the date and climate; the season follows."
  - "Add a sky with `WeatherSkyMaterial`, a `SnowCover3D` or water nodes as needed; each reads the same map."
share: "sky-clouds.jpg"
---
