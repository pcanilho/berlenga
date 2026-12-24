### Changed
- Path tracing: gas volumes, water with its caustics, and subsurface scattering compile out of the ray generation shader while the scene has none, so it needs fewer registers and spills less.
