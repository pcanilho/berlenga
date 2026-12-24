### Changed
- Ground tiles with some pixels no page serves draw only those pixels with the full ground shader, and the rest with the small one (`rendering/terrain/virtual_texture/page_shader_split`).

### Added
- `RenderingServer.instance_geometry_set_color_material` takes a pick material: two materials share an instance's pixels in the opaque color pass.
