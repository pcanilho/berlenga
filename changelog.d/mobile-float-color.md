### Added
- Mobile renderer: 3D colors are kept in a float format of the same size (B10G11R11) where the GPU supports and compresses it, so glow and tonemapping see lights brighter than 2 as Forward+ does (`rendering/viewport/mobile_color_format`).

### Fixed
- Mobile renderer: the alpha of `HALF_RES_COLOR` and `QUARTER_RES_COLOR` in a sky shader came out doubled.
- Mobile renderer with HDR 2D: colors that a sky shader draws at half or quarter resolution came out half as bright.
- Mobile renderer with HDR 2D: a camera with attributes (exposure, depth of field, night vision) took twice the sky's light.
