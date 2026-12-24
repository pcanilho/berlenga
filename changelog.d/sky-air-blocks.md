### Fixed

- Clear sky behind reprojected clouds is no longer drawn in flat blocks of 8x8 pixels (4x4 with `reprojection_block` 4x4). `SCREEN_UV`, fog and `QUARTER_RES_COLOR` in a sky shader's half resolution pass are read at the pixel it draws.
