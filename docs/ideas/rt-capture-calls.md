# Vertex captures by one call a group

Path tracing captures the final `vertex()` output of every surface whose vertices move, as a point draw that writes the
capture arena. Plants on tet cages capture only their cage's corners, so a valley has thousands of small captures: 4,100
draws a frame on the slope with twice the usual plants loaded in the cloud, 2,200 with half. Recording them, tracking
their uniform sets and handing them to the driver was the largest part of what the path tracer's set-up cost the
processor there (docs/ideas/persistent-instances.md has the part before it).

## What others do

- **Multi-draw indirect with everything reached by index or address** ("approaching zero driver overhead", Everitt,
  Foley, McDonald, Sellers, GDC 2014; Haar and Aaltonen, *GPU-Driven Rendering Pipelines*, SIGGRAPH 2015). Draws that
  share a pipeline and mesh become commands of one call; what differed between them is read from a buffer by the
  draw's index. Khronos's [multi-draw indirect sample](https://docs.vulkan.org/samples/latest/samples/performance/multi_draw_indirect/README.html)
  is the same with Vulkan's buffer device addresses.
- `VK_EXT_device_generated_commands` (2024) could also change the pipeline and the push constants between commands. Not
  needed: after sorting, a call's captures differ in their MultiMesh alone.

## As built (24 Dec)

- Captures were already sorted by shader, material and mesh. Neighbours with the same pipeline, vertex array, material
  set and output are now commands of one indirect call (`RenderForwardClusteredPT::_add_rt_capture()`).
- `RTCaptureCall`, 48 bytes a capture, holds what the push constants and set 2 held: the instance's index, the
  MultiMesh's offsets, its part words and the addresses of its records, states and parts. The scene shader's
  `transforms`, `instance_states` and `assembly_parts` are references in the capture variant, as in the visibility
  resolve.
- A command's place in its call is in the top 14 bits of its first instance, the copy in the lower 18. So no draw index is
  needed, which this driver doesn't turn on (`shaderDrawParameters`). A capture of more than 262,144 copies has a call of
  its own that uses all the bits.
- The buffers reached by address are declared to the frame graph (`draw_list_add_buffer_read()`), so the captures still
  wait for the MultiMesh writes and the Instance State pass.
- Diced captures keep their own indirect command.
- `BERLENGA_CAPTURE_CALLS_APART=1` gives every capture its own call, for comparison.
- Counters: `rt_capture_draws`, `rt_capture_calls`.

## Measured (lavapipe on 4 cores, no GPU work; not timed on a 4090)

- The valley's slope, 18 plant tiles, default settings: 2,139 draws in 337 calls on the last frame.
- The path traced meadow (`meadow_pt`'s arguments): 2,249 draws in 128 calls. The usual valley view (`valley_pt`'s): 36 in
  20. `tools/perf_reach.json` holds both to a limit.
- Two launches of the slope, five blocks of 30 frames each: "RD graph compile and record" 4.7 to 3.4 ms, though every step
  this change doesn't touch was 10 to 30% slower in the second launch. "RT Vertex Capture" 5.3 to 5.4 ms in the same two,
  so about a sixth less.
- In function profiles (6,500 samples each, the first with twice the plants) recording the draws and closing their list
  went from about 14% to about 6% of what `_render_scene()` takes.
- 0 px between before and after: nine `persistent_mm` scenes, `displaced_varyings`, `instance_bones` swaying, `dice` with a
  diced MultiMesh, and particles whose material moves its vertices.

What is left of the captures is their plan (`prepare_vertex_captures()`), twice the size of this.
