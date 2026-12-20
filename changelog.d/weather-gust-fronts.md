### Added
- Weather: `WeatherMap3D.add_gust_front` sends a travelling gust front across the map (a squall's outflow, a train's slipstream): every wind reader, the world contract's `wind_at` and the shaders' `weather_wind` feel it, with a measured rise and decay, a Gaussian across its path and the Wood et al. outflow profile with height.
