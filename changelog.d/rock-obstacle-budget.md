### Changed
- `RockField3D` keeps at most 16 MB of the stone lists behind `get_obstacles()` and `get_wind_obstacles()`, where it kept every stone ever asked for until a rebuild. `get_obstacle_memory()` tells how much it holds.
