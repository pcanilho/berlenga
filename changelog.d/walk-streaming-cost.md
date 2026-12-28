### Changed

- Landscape3D: a walking camera no longer redoes the whole relief and cliff maps every 16 m, only the strip it walks onto. That was a long frame each time.
- Grass: the current in rivers and floods is sampled a few rows a frame, and only where new ground comes in as the camera walks.
