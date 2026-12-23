### Changed
- Reflection probe faces up to 512 pixels are drawn without a depth prepass, so solid objects are recorded once instead of twice. Setting `rendering/reflections/reflection_probes/no_depth_prepass_max_size`; Forward+.
