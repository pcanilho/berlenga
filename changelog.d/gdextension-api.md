### Added
- Each release carries the GDExtension API files (`extension_api.json`, `gdextension_interface.h` and `.json`), so C++ (godot-cpp) and Rust (godot-rust) extensions can use Berlenga's classes.

### Fixed
- `PhysX.joint_set_slerp_drive`: `torque_limit` defaults to -1.0 (no limit) instead of infinity, which godot-rust could not generate.
- `Streamline` enums are bound to their class, so godot-rust can generate `Streamline.set_parameter` and `get_capability`.
- `SnowCover3D.add_mound`: `ceiling` defaults to 1e30 instead of infinity, for godot-rust.
- `GroundSurface3D.track_mud`: `wet` and `print` have no default any more (godot-rust cannot generate a `Vector4` default); pass `1.0, Vector4()` for the old behaviour.
