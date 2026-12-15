### Added
- Optional visibility buffer resolve for Forward+: still opaque meshes shade once per pixel from the prepass's triangle IDs instead of in the colour pass (`rendering/forward_clustered/visibility_resolve`, off by default).
