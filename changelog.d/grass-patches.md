### Added

- Path tracing: a resting grass tile is traced as one acceleration structure of all its blades, one top-level instance a tile instead of one a blade (`rendering/pathtracing/grass_patches`, on by default). Baked on the GPU, again only when a blade's place changes. The image is the same but for rounding at blade edges.
