### Added
- 2D polygons, circles, antialiased lines and triangle arrays share a few large buffers, so canvas items redrawn every frame no longer make and free buffers for each shape. Setting `rendering/2d/batching/shared_polygon_buffers`, on by default; Forward+ and Mobile.
- `BERLENGA_FRAME_CPU_STATS` prints `queued_calls`, the server calls the render thread runs between frames.

### Fixed
- 2D polygons with bones and weights are drawn, in their rest pose; they were refused unless they had four indices per vertex.
- `canvas_item_add_triangle_array()` with a `count` below its number of indices no longer writes past the end of its index buffer, and draws nothing with a `count` of 0.
