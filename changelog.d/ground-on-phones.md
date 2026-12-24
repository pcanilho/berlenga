### Added
- Mobile: the ground's pages are chosen by what the camera sees (`rendering/terrain/virtual_texture/feedback`), as on Forward+, on devices whose fragment shaders can write storage buffers.
- Mobile: ground whose pages are all in is drawn with a shader that only reads them.
- TerrainVirtualTexture: `get_page_format()`, how the pages are stored.
- RenderingDevice: `SUPPORTS_FRAGMENT_PIPELINE_STORES`.

### Fixed
- Ground page cache: a small `rendering/terrain/virtual_texture/cache_pages` (8, which the setting allows) could never come into use, because the coarsest level alone needed more pages than it holds.
- Mobile: every material was depth tested after it was shaded, because it might open the camera cut-out and also reports what it reads. The cut-out is left out of the shaders until one opens, so hidden surfaces are skipped early.

### Changed
- Mobile: ground pages take five compressed atlases instead of eight, in ASTC and EAC on phones without BC formats, and the cache is sized for phones (12, 14, 16 and 20 pages a side by quality level).
