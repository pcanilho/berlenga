### Added
- Each release carries the GDExtension API files (`extension_api.json`, `gdextension_interface.h` and `.json`), so C++ (godot-cpp) and Rust (godot-rust) extensions can use Berlenga's classes.

### Fixed
- `PhysX.joint_set_slerp_drive`: `torque_limit` defaults to -1.0 (no limit) instead of infinity, which godot-rust could not generate.
- `Streamline` enums are bound to their class, so godot-rust can generate `Streamline.set_parameter` and `get_capability`.
