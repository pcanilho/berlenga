### Changed
- Path tracing: a small ray query looks for blended surfaces before a path walks through them, so a scene with a little spray or glass no longer sends a second full ray for every step of every path. The picture is the same; `rendering/pathtracing/blended_layer_probe` turns it off.
- Path tracing: `BERLENGA_PT_LEAF_COUNT=N` also prints `RT_LAYER_COUNT` (how many path steps looked for blended surfaces, and how many were spared the walk) and `RT_BLENDED_MATERIAL` (which materials those surfaces have).
