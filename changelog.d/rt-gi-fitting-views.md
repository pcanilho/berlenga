### Fixed

- Ray-traced GI: viewports with 3D MSAA or two views, which keep the raster ambient light, no longer gather a scene for its rays, and the boot splash no longer prints a warning about it.
- Ray-traced GI: a viewport with `use_pathtracing` off, such as an in-world screen, takes none, and GrassField3D's bake of its far colour no longer traces rays through its blades.
