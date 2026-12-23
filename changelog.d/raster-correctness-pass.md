### Fixed

- Kept sun shadows no longer stay as they were when a material or global shader parameter, a mesh's vertices or the camera's distance changes the caster's shape, or when a fire burns it.
- Grass drawn in patches of under 64 blades, or with shadow thinning or MultiMesh culling off, no longer casts up to four times too much shadow.
- GPU culling no longer cuts objects that their material moves out of their mesh's box when the node declares the room (extra cull margin, custom AABB or vertex motion bound).
- The visibility resolve pass no longer leaves holes where a material moves vertices past its mesh's box.
- Screen-space contact shadows no longer darken open ground under an orthographic camera.
- HLOD3D's far stand-ins keep a source's shadow off when it is off, and its MultiMesh instance colours.
- Impostors baked from custom shaders use the shader's default for parameters that are not set.
- Changing GrassField3D's wind response at run time also changes how far the other plants lean, and their shadows follow.
- Lamps, decals and reflection probes reach the last pixel rows and columns of windows whose size is just past a multiple of 32.
- Rigged trees with parts broken off keep them off past TreeWind3D's wind range, however small the part looks, and are posed as rarely as whole trees far away; a tree broken or thrown past that range, as by an avalanche, shows it at once.
- Far grass (GrassField3D's far rings and shell) no longer grows on sealed ground (roads, roofs) where the near blades leave it bare.
- Screen-space contact shadows no longer darken leaves lit from behind: the leaf took itself for what stands in its light.
