### Changed
- WeatherMap3D: the cloud light grid's last stage (its filtered levels, the empty-space grid and the cloud sky map) runs on the worker pool, and the main thread only uploads the result: it held one physics step 80-90 ms about every 10 s.
- With `BERLENGA_SLOW_TICK_MS` set, WeatherMap3D prints `WEATHER SLOW STEP` with the time of each part of a slow physics step.
