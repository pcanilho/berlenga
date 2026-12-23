### Changed
- Path tracing: `rendering/pathtracing/multimesh_cache_cpu_transforms` is on by default; MultiMesh transforms reach the path tracer from a CPU mirror instead of a first-use GPU readback (worst frame 201 -> 192 ms on an RTX 4090 meadow, peak RAM and video memory no higher, no visible change).
