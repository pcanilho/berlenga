### Changed
- The path tracer's light visibility memory (rendering/pathtracing/light_visibility_memory) turns itself off while the scene has only directional lights, where it cannot change a light choice; the image is unchanged.
