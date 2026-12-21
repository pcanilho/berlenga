### Added
- Path tracer: `rendering/pathtracing/shadow_transmittance_roulette` (off by default) plays Russian roulette on the light a shadow ray carries through back-lit and transmissive casters, so a ray through dense grass runs fewer caster materials.
