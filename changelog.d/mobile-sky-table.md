### Changed
- Mobile: the weather sky draws the air into a small table of directions, a few rows a frame, instead of marching it for every pixel (`rendering/environment/sky/mobile/quarter_res_table`), and keeps its clouds at half resolution (#1203).
- `WeatherMap3D` without a `sun_light` finds the sky's sun itself for the clouds' shadow in the air and their light, which it marched for every pixel before (#1203).

### Added
- Sky shaders: `QUARTER_RES_TABLE` and `quarter_res_table()` (#1203).
