### Fixed

- Weather held still (`WeatherMap3D.time_scale` 0) updated all its cells on every physics step instead of `update_rate` times a second.

### Changed

- The weather's cell update reads the mountain wind and the cold valley air once per cell, and works out rain or snow only where it falls. The rain searches for moving bodies only while drops fall, and the ground's half-second updates no longer all land on one physics step.
- The ground reads the water over it in one batch, and the flow and sediment only where there is water. The sky's near ground colour is read one point a step.
