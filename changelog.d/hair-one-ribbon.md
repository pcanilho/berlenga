### Changed

- `PhysXHair3D` sends one ribbon a strand to the rasterizer instead of two, one of which drew nothing: half the vertices and triangles in every pass, the same picture. The path tracer keeps both (#1051)

### Fixed

- Strand hair is there when path tracing is switched on while the hair is paused (#1051)
