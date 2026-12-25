### Added

- `render_mode thin_shadow_caster`, for surfaces a pixel or two wide such as grass blades. Contact shadows (`directional_shadow/screen_space_shadows`) take them to be one pixel deep, so a blade draws a line on the ground and no longer a black wedge; every other surface keeps `screen_space_shadows_thickness`. A directional light's shadow pass moves them towards the light by the shadow bias its receivers apply, so casters shorter than the bias keep their shadows. GrassField3D's blades and PlantGenerator's herbs use it: short turf shades its ground again.
