### Changed
- Path tracing with `rendering/pathtracing/mesh_lod`: trees placed one per `MeshInstance3D` (under `HLOD3D`, `WorldPartition3D` or anywhere) now trace their far micromap planes in place of their parts once both pass the 4 px screen test, as trees under MultiMesh records already did. `RenderGeometryInstance::set_assembly_owner_mesh()` is new.
- `HLOD3D` and `WorldPartition3D` give the plants they place a motion bound (`GeometryInstance3D.vertex_motion_bound`) at runtime, from the weather's wind, as `VegetationField3D` does for its cells. Meshes drawn only with built-in materials get a bound of 0.
- HLOD bench: `--weather-wind=U`, `--pt-wait-max=S`; with `--pt` each shot waits for the path tracer, and RESULT lines add `primitives`.
