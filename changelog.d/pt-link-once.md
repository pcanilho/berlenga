### Changed
- The path tracer records the materials each launch traced and builds their hit groups at start-up on the next launch (rendering/pathtracing/precompile/recorded_hit_groups), so each pipeline variant links once while a scene loads instead of relinking as each material arrives.
