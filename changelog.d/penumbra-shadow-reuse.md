### Added
- Path tracing: optional penumbra-only shadow rays at a camera ray's first hit, which reuse last frame's outcome where the pixel is in no penumbra of its light (rendering/pathtracing/shadow_penumbra_reuse, off by default).
- Path tracing: optional light power culling, where dim distant tails of positional lights reach a point on random frames, weighted to keep the average (rendering/pathtracing/light_power_culling, off by default).
