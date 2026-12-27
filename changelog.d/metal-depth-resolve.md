### Fixed
- Mobile renderer on Metal: screen-space ambient occlusion and subsurface scattering show with 3D MSAA too. The Metal driver resolves the depth at the end of the pass. Where a GPU can't do that, a warning says what is left out.
