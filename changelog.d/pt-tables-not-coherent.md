### Changed
- Path tracing: the light visibility memory, the radiance cache and the caustics maps are read through the shader core's own cache. They were declared `coherent`, which skips it, though a trace only reads what earlier passes wrote (#753).
