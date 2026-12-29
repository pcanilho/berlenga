### Added
- Mobile: strand hair takes the sun's and the sky's light once per strand point instead of at every pixel (`physics/physx_3d/hair/light_per_point`, on for phones).
- Shaders: `render_mode sun_and_sky_in_vertex` with `vertex_sun_direction()`, `vertex_sun_light()`, `vertex_sky_light()` and `vertex_sky_reflection()`, for materials that light themselves in vertex() in the Mobile renderer.

### Fixed
- Strand hair in raster took the sky's light from behind it, as its normals faced away from the camera.
