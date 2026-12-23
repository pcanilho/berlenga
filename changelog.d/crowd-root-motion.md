### Added

- Root motion for animated crowds: `BakedBoneAnimation.bake()` keeps the player's root motion track, `MultiMesh.apply_root_motion()` walks the instances by it (#660).

### Fixed

- `BakedBoneAnimation.bake()` follows clips that move the skeleton's node, and works outside the scene tree.
- Animated crowds: a bake with one bone no longer draws every figure in the same place on Forward+ and Mobile, and meshes with eight bone weights keep their shape.
- Animated crowds keep playing in low processor mode.
- `BakedBoneAnimation.bake()`: a clip without a track for a bone no longer takes that bone from the clip before it.
- Animated crowds: poses between baked frames follow a curve, and bakes default to 60 frames a second, so close-ups match a live skeleton.
