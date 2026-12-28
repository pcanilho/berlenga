### Added
- `DITHER_COORD` in `fragment()` of spatial shaders: `FRAGCOORD.xy` for a dither, which in a shadow pass counts the light's own texels.

### Fixed
- The shadow of a material with a dithered distance fade no longer changes its dots when what casts it comes to rest.
- Displaced materials on animated crowds with 4 to 7, 12 to 15, ... bones no longer read a `DISPLACEMENT_SPACING` meant for diced meshes.
