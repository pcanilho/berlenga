### Fixed
- WeatherMap3D: with drifting clouds that change, one frame every three seconds was several milliseconds longer. The map of the cloud cover is now worked out ahead of time on one worker instead of on all of them at once. (#1017)
