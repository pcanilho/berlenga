### Changed
- Terrain: the ground `GroundSurface3D` draws round a character reads the virtual texture's pages wherever nothing has marked it, and the path tracer's camera rays shade it with the small ground shader. Setting `rendering/terrain/virtual_texture/patch_pages` (on).
