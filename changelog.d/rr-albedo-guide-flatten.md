### Added
- Path tracing: `rendering/pathtracing/rr_albedo_guide_flatten` fades DLSS Ray Reconstruction's diffuse albedo guide toward grey where one pixel covers more than a leaf (2 to 15 cm of world), as NVIDIA's RTX Mega Geometry forest demo does, to steady sub-pixel canopy. Off by default.
