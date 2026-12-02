### Added
- PhysXDestructible3D.anchored_chunks: chunks held by the world (a ledge's chunks set into a hillside); a piece carrying one stays where it lay when the object breaks.

### Fixed
- Godot Physics honours PhysXDestructible3D.max_depenetration_velocity: pieces split inside their surroundings are eased out instead of thrown.
