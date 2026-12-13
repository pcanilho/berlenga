### Added
- Path tracing: every material has a second hit group for rays past the camera's hit, built with `RAY_IS_PRIMARY` false and the camera-only work (guides, depth, light reuse) left out, so bounces and shadow rays run a smaller shader; a material can branch on `RAY_IS_PRIMARY` to give bounces a cheaper look-up (rendering/pathtracing/bounce_hit_groups).
