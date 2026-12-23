### Changed
- Path tracing: `rendering/pathtracing/shadow_transmittance_roulette` defaults to 0.25; shadow rays through stacks of back-lit casters end early by Russian roulette (PT trace -15% on an RTX 4090 meadow, unbiased, no visible change).
- Weather: `WeatherMap3D.cloud_cell_table` and `WeatherMap3D.cloud_sky_vis` are on by default (path-traced half-res sky pass -6% and -5% on an RTX 4090 meadow, same image). The grass and weather benches take `--no-cell-table` and `--no-sky-vis`.
