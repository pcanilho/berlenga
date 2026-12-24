### Changed

- With `rendering/forward_clustered/visibility_resolve` or `visibility_resolve_multimesh` on, a view whose normals nothing reads (no ambient occlusion, reflections or GI) keeps a depth pre-pass that runs no materials: it writes the triangle IDs beside the depth, without normals. The performance report's `prepass_writes` tells which form ran.
