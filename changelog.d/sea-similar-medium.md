### Changed
- Path tracing: past `rendering/pathtracing/medium_max_scatter_events`, a path in water goes on scattering in the similar medium (sigma_s (1 - g), isotropic) instead of only absorbing, so the cap keeps most of the water's multiple scattering.

### Added
- Water bench `--dlss=S` (path traced through DLSS at scale S) and the timing switch `BERLENGA_RT_RADIANCE_OPAQUE=1` (camera and bounce rays run no any-hit).
