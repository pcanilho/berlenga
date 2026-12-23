### Fixed

- `PhysXHair3D` hair comes to rest: the push of `volume_stiffness` was past what its time step can carry, so strands of a still head jumped a few millimetres every frame.
- Path traced strand hair is never shown in its unposed shape while it waits for its acceleration structure, and with several heads in view the one farthest behind on screen is rebuilt first. Hair at rest is no longer rebuilt.
- `PhysXHair3D` follows the skeleton as it is drawn: with a modifier on it (look at, IK, spring bones), bound hair and the body it collides with were left at the pose without it.
