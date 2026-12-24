### Changed
- Path tracing: after a bounce fewer shadow rays filter through grass blades and leaves, in proportion to the light the path still carries (`rendering/pathtracing/thin_shadow_share_by_throughput`, on). Average brightness and noise stay the same.
