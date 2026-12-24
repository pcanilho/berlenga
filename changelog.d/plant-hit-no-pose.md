### Changed
- Path tracing: a hit on a wind-moved plant no longer works out its wind, trampling and snow again. Its hit shaders are 29% (camera) and 47% (bounces) smaller, and there is no second copy of each captured plant's vertices.
- Shaders: `IN_SHAPED_HIT` is true at a path traced hit on a surface that `vertex()` already moved, and `render_mode rt_vertex_hit_no_inputs` leaves `vertex()`'s inputs out of its captures.
