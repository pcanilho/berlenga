### Added

- Animated crowds (`BakedBoneAnimation`, `MultiMesh.baked_animation`) on the Compatibility renderer: a transform feedback pass poses every instance's bones and the vertex shader skins from them; each figure is culled and gets its LOD on its own (#660).

### Fixed

- Compatibility renderer: the far directional shadow cascades no longer vanish on every other frame with `rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame` on.
