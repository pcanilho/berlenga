### Fixed
- `PhysXHair3D` with `binding_mesh`: hair far enough away to be drawn as thick strands now follows the skinned mesh,
  and the hair's bounds (culling, deep opacity shadows) move with it instead of staying at the rest pose.
  `docs/bench/hair_binding` checks both and fails when they don't hold.
