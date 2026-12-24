### Added

- Path tracing: the parts of a plant drawn as mesh parts under a MultiMesh are traced as one acceleration structure, one top-level instance a plant instead of one a part whose boxes all overlap, resting or swaying (`rendering/pathtracing/merge_plant_parts`, on by default).
