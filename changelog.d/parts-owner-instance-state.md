### Fixed

- Mesh parts drawn under MultiMesh records (`ArrayMesh.parts`) now see their owner MultiMesh's instance state: the uniform sets their draws use are rebuilt when the owner's state buffer is created, instead of keeping the placeholder they were first made with. PlantGenerator's instanced bamboo twigs and TreeGenerator's instanced shoots read their plant's per-plant wind, ground, snow and fire values from it, once per plant, instead of working them out again for every vertex (#686).
