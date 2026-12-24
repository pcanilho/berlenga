### Changed

- Contact shadows (`directional_shadow/screen_space_shadows`) take each caster to be as deep as one pixel is wide, so a grass blade draws a line on the ground and no longer a black wedge. `screen_space_shadows_thickness` now defaults to `0`, which means that; a value above 0 is a fixed share of the distance, as before (it was `0.005`).

### Added

- `render_mode thin_shadow_caster`: a directional light's shadow pass moves the surface towards the light by the shadow bias its receivers apply, so casters shorter than the bias keep their shadows. GrassField3D's blades and PlantGenerator's herbs use it: short turf shades its ground again.
