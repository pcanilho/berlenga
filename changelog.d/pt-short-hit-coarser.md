### Changed
- Path tracing: the short camera hit shader for terrain reads a coarser page itself where its own is not ready, instead of tracing a second ray. Setting `rendering/terrain/virtual_texture/short_hit_coarser` (on).
