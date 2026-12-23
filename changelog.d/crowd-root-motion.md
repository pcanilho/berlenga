### Added

- Root motion for animated crowds: `BakedBoneAnimation.bake()` keeps the player's root motion track, `MultiMesh.apply_root_motion()` walks the instances by it (#660).

### Fixed

- `BakedBoneAnimation.bake()` follows clips that move the skeleton's node, and works outside the scene tree.
