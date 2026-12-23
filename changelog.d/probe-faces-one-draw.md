### Changed
- Reflection probe faces up to 512 pixels are drawn without a depth prepass, so solid objects are recorded once instead of twice. Setting `rendering/reflections/reflection_probes/no_depth_prepass_max_size`; Forward+.
- A reflection probe updated a few faces a frame (`rendering/reflections/reflection_probes/update_always_faces_per_frame`) shares its faces out so that every frame draws about as many objects, instead of opposite faces together.
