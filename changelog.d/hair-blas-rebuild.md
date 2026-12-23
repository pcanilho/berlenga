### Added

- `PhysXHair3D.teleport_distance`: a head moved farther than this in one frame (3 m by default) starts its strands over in their groomed pose at the new place, instead of dragging them there.

### Fixed

- Path traced strand hair no longer gets several times slower to trace as it swings: strands over 2 cm have their acceleration structure rebuilt instead of refitted, when they moved and otherwise as often as the build budget pays for.
