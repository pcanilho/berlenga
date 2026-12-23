# 2D polygons in shared buffers

Setting `rendering/2d/batching/shared_polygon_buffers`, on by default. Forward+ and Mobile.

## The problem

A canvas item's `_draw()` turns each circle, polygon, antialiased line, arc and triangle array into a polygon with its
own vertex buffer, vertex array, index buffer and index array. An item redrawn every frame (a map, a gauge, marks over
the 3D view, water drops painted into a viewport) frees all four and makes them again each time: driver allocations, a
staging copy each, dependency tracking, and the frees a few frames later. Sampled on the render thread of a night
street scene, this was about 40% of the time spent on queued server calls, before the frees.

## What others do

- Unity's UI renderer writes elements into pages of one large vertex and index buffer. An element that changes gets a
  new range in the same page and the others are left alone ("Built for performance: the UIElements renderer", Unite
  Copenhagen 2019, slides 17-19).
- Skia Graphite's `DrawBufferManager` (Chrome M143, 2025) hands out ranges of larger buffers for vertices and indices
  and reuses them, through a transfer buffer where the target cannot be mapped.
- Godot moved the canvas's instance data to dynamic buffers (PR 104566), not its polygons.

## What it does

`CanvasGeometryPool` (`renderer_rd/storage_rd/canvas_geometry_pool.h`): pages of 256 KB of vertices and 128 KB of
indices, first-fit ranges in each (`DeferredRangeAllocator`), and a copy in memory. Making a polygon takes a range and
writes to the copy; the ranges written since the last frame go to the GPU in one command per page
(`RenderingDevice::buffer_update_ranges()`), before the first canvas of the frame. Ranges within 1 KB of each other are
one copy; what lies between others is not sent, so a few shapes redrawn among many still ones cost their own bytes. (In the
bench with 50 of 3,050 shapes redrawn that is 4 to 7% less than sending all between the first and the last, as first fit
keeps the redrawn ones together; it matters where holes lie far apart.) Freed ranges are reused at once, with no wait for the frames in flight: the update is a command on the
GPU's timeline, ordered by the render graph after the draws that read the old bytes.

A polygon binds its range with `draw_list_bind_vertex_buffers_format()` and `draw_list_bind_index_buffer()` (new, a range
of an index buffer), so it has no vertex or index array object. The vertex formats, eight at most, are kept.

Polygons larger than half a page have buffers of their own, and so do those whose indices point past their vertices
(they would read another polygon's). An empty page is freed after 120 frames, but one.

Fixed on the way: polygons with bones and weights were refused unless they had four indices a vertex, and a triangle
array with a `count` below its indices copied all of them into a buffer sized for `count`.

## Not covered

- Consecutive polygons are still a draw each: their transform and material are push constants.
- The Compatibility renderer makes a buffer per polygon as before.

## Bench

`docs/bench/canvas_polygons` (`--shared=0|1`): 200 items redrawn every frame on the screen and in a SubViewport, hidden
and shown, with every kind of polygon and one too large for a page. Pictures are byte-identical to the build before, with
the setting on and off, in Forward+ and Mobile; no Vulkan validation errors.

Render thread with 1,000 items, drawing skipped in the driver so that only processor time is left (4-core cloud machine,
mean ms a frame, off then on):

| | own buffers | shared |
|---|---|---|
| queued calls between frames | 8.26 | 4.02 |
| next frame (the frees) | 4.09 | 0.56 |
| submit and present | 2.76 | 1.89 |
