### Changed
- Path tracing: the time-sliced band of the sky's radiance map runs beside the trace on its async queue instead of ahead of it (rendering/pathtracing/sky_band_beside_trace, on; same image).

### Fixed
- Sky: a time-sliced real-time radiance map no longer overwrites a roughness level with the raw quarter resolution sky between compositions.
