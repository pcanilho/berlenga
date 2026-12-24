### Added
- Viewport: adaptive variable rate shading (VRS_ADAPTIVE; rendering/vrs/mode = Adaptive, off by default) shades flat, low-contrast tiles of the raster colour pass at a coarser rate from the last frame's image, and keeps detailed tiles and materials that can discard at full rate (rendering/vrs/adaptive_sensitivity). Under a temporal upscaler the rates stop at 2x2 (#452).
