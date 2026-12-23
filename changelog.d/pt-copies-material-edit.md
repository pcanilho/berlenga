### Fixed
- Path tracing: copies of a MultiMesh entered one by one (emissive ones, and all with `rendering/pathtracing/gpu_tlas_records` off) follow an edited material again; with `rendering/pathtracing/persistent_instances` on they kept its old parameters.
