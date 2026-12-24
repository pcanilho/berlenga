### Changed

- `LeafFall3D`: leaves in the air are stepped four at a time (SSE or NEON), about half the cost, and fall as before (#917).
- `WeatherMap3D`: a wind lookup (`get_wind_at()`) costs about half: gusts and eddies are summed four numbers at a time (#917).
