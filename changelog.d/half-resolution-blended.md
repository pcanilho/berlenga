### Added

- Mobile: `BaseMaterial3D.half_resolution`, `SmokeMaterial3D.half_resolution` and `render_mode half_resolution` draw soft blended surfaces (smoke, dust, mist, fire) at half the pixels each way, with an upscale that keeps the edges in front of them. Off by default; `rendering/shading/half_resolution/enabled` turns them all back (#1313).
