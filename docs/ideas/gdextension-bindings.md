# C++ and Rust through GDExtension

Status: built 2 Dec 2026. Releases publish the API files; godot-cpp and godot-rust test extensions run against them.

## Why

Game code may be written in C++ or Rust rather than GDScript. Both languages reach the engine through GDExtension,
which needs a description of the engine's classes. Godot's own description lacks every Berlenga class (WeatherMap3D,
TerrainGenerator3D, PhysX nodes and so on), so each release has to publish its own.

## What the bindings read (primary sources, read 2 Dec)

- **Godot**: `--dump-extension-api` writes `extension_api.json` (classes, methods, enums, defaults, the
  build's `precision`); `--dump-gdextension-interface` writes the C header; since 4.6
  `--dump-gdextension-interface-json` writes `gdextension_interface.json`, the same interface as data
  (docs.godotengine.org/en/stable/engine_details/engine_api/gdextension/gdextension_interface_json_file.html).
- **godot-cpp** (github.com/godotengine/godot-cpp, master 327ba4a, `tools/godotcpp.py`): `custom_api_file=<json>`
  replaces the API; `gdextension_dir=<dir>` replaces both `extension_api.json` and `gdextension_interface.json`
  (it generates the header from the JSON). `precision=double` must match a double build's dump. `build_profile`
  limits the generated classes.
- **godot-rust** (github.com/godot-rust/gdext, crate `godot` 0.5.6, `godot-bindings/src/godot_json.rs`): feature
  `api-custom-json` with `GDRUST_GODOT_API_JSON` (older name `GODOT4_GDEXTENSION_JSON`) and
  `GDRUST_GODOT_INTERFACE_JSON`; without the interface file it falls back to its newest bundled header. Feature
  `api-custom` instead runs the editor named by `GDRUST_GODOT_BIN`/`GODOT4_BIN` to dump it at build time.
  Classes Godot marks experimental (CompositorEffect, Navigation*, ...) are left out unless the
  `experimental-godot-api` feature is on; a class deriving from one then stops the build, so Berlenga needs it
  (PhysXFlowRenderEffect and PhysXFlowTracedEffect derive from CompositorEffect).
- **Forks**: Redot publishes a separate binding repository, redot-cpp (github.com/Redot-Engine/redot-cpp), rather
  than bundling it in the editor. Neither Godot nor its forks ship the bindings inside the engine.

## What was built

- Release workflow: the Linux x86_64 job dumps the three files and publishes
  `berlenga-gdextension-api-<sha>.zip`; `.github/scripts/extension_api_check.py` warns on entries godot-rust rejects.
- Two engine bindings godot-rust rejected (godot-cpp accepted both):
  `PhysX.joint_set_slerp_drive(torque_limit = inf)`: Rust has no `inf` literal; now -1.0, negative meaning no limit.
  `Streamline` enums were global C++ enums bound inside the class, so the API named a global enum that did not exist;
  now `VARIANT_ENUM_CAST_EXT(..., Streamline::...)`.
- Test extensions (not committed): a godot-cpp and a godot-rust `Node` that create a `WeatherMap3D` and a
  `TreeGenerator`, set and read back properties, and quit. Both print the expected values headless.

## Open

- Releases are single precision. A double-precision game builds its own editor with `precision=double` and dumps
  its own files; godot-cpp then needs `precision=double` and godot-rust the `double-precision` feature.
- No C# / .NET edition (not asked for).
