### Changed
- Landscape3D: the ground's page cache holds 900 pages instead of 576 by default (`rendering/terrain/virtual_texture/cache_pages` 30, about 240 MB more video memory; 16, 22, 30 and 36 by quality level), sized from what a 1080p mountain view asks for.
- Ground seen at grazing angles, at the edge of a steep face and across folds reads the baked pages instead of running the full layer blend.
- Path tracing: ground seen in a mirror or through water asks for its own pages, so it is as sharp as ground seen directly.

### Fixed
- Under an upscaler the ground asked for other pages than those baked for it, so much of it ran the full layer blend.

### Added
- TerrainVirtualTexture: `get_capacity()`, `get_feedback_count()` and `get_feedback_held_share()`, the cache's size, the pages asked for and its hit rate.
