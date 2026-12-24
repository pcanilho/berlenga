### Changed
- Path tracing: camera hits on terrain that the short hit shader leaves (footprints, stones, ledges, a missing page) are drawn from the terrain virtual texture's pages too, with those details on top, so no hit blends the material's layers. Setting `rendering/terrain/virtual_texture/always_pages` (on).
