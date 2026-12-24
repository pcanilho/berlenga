# Pass overlap: geometry of one pass beside the shading of the last

A tile-based GPU (Mali, Adreno, Apple) runs a render pass in two parts: first all its vertex work, sorted into tiles, then the
fragments, tile by tile. The two run on different queues, so the next pass's vertex work can run while the last pass still
shades. A barrier whose destination names the vertex stage stops that: the GPU's vertex queue then stands idle until the last
fragment of the pass before.

Until now the render graph gave every draw list one set of stages, vertex work to colour output, and used it for all its
waits. A pass that only *samples* the last pass's colour made its own triangles wait for it too: every pass, every frame.

## Research (latest first)

- Pete Harris (Arm), "Mobile best practices", Vulkanised 2025: name the earliest source and the latest destination stage that are right;
  a fragment-to-vertex dependency serialises the queues.
  <https://www.vulkan.org/user/pages/09.events/vulkanised-2025/T18-Pete-Harris-Arm-MobileBestPractices.pdf>
- Khronos Vulkan samples, "Using pipeline barriers efficiently": on a Mali phone, `FRAGMENT` instead of all graphics as the
  destination of a G-buffer's barrier gave 13% of the frame's time.
  <https://docs.vulkan.org/samples/latest/samples/performance/pipeline_barriers/README.html>

## How it works

- **Which bindings vertex work reads** comes from the shader. A scene shader declares some forty bindings in an include shared by
  both stages, so its module lists all of them. Reflection now looks at which ids the functions of the vertex (tessellation,
  geometry, task, mesh) module name; a binding none of them names is not read there (`ShaderUniform::pre_raster`). It only
  errs to one side: a number that happens to equal an id counts as a use. A module that reads memory by address counts as
  reading everything.
- **A draw list has two barriers** instead of one (`RecordedCommand::split_barriers`). The first is for what its vertex work reads
  (vertex, index and indirect buffers, density and rate maps, the bindings above) and holds back the whole pass, as before.
  The second is for the rest (attachments, what only the fragments read) and names only the stages after vertex work. A
  texture and its slices are always in one of the two, so their layout changes keep their order.
- **Later readers.** A barrier that leaves vertex work out has not made the resource visible to it. Each resource remembers what
  its last barrier reached; a later draw list whose stages it didn't reach gets a barrier from the same writer (or, for a
  texture changed this frame, that barrier is widened).
- **A read of what the last frame also read** no longer makes vertex work wait for that frame's fragments; its writes still do.

`rendering/rendering_device/pass_overlap` (on), followed at run time; `RD_PASS_OVERLAP=0/1` overrides it. Off is the old
single barrier.

A compute list with an indirect dispatch has two barriers as well: the stage that reads the dispatch's size comes before all vertex
work, so a wait there holds that back too.

## Does it run?

`RenderingServer.get_perf_feature_counters()` counts the barriers that wait for fragments (`shading_barriers`) and those among them
that hold back vertex work (`shading_barriers_vertex`), since the start. `docs/bench/mobile_smoke`, 12 shots:

| | Wait for fragments | Hold back vertex work, off | on |
| --- | --- | --- | --- |
| Mobile, 290 frames | 7,268 | 6,970 | 25 |
| Forward+, 98 frames | 2,468 | 2,082 | 2 |

All 13 Mobile and 5 Forward+ stills are the same to the bit, on and off. What it saves on a phone is not measured yet.

## Checked with synchronization validation

`VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT` with `--gpu-validation --extra-gpu-memory-tracking` (without
the last, small buffers share one Vulkan buffer, and the layer takes a copy into one for a write to its neighbour). No reports, on
or off, in `mobile_smoke`, `phone_cloth`, `phone_fluid` and `examples/ship_harbour`. It found faults that were there before, hidden or not,
all fixed with this change:

- An uploaded texture's change to the sampled layout named no reader (`dst_access` 0). No draw has a barrier for such a texture.
- A render pass resolves depth in the colour output stage, not in the depth tests; the barriers around a depth resolve target
  now name it (26 reports with 4x MSAA).
- Two found by reading: a buffer read in one way and then in another waited for the first read, not for the write; and a slice handed
  back to its texture's layout was visible only to the command that handed it back.

`docs/bench/pass_overlap` makes the passes whose waits are easy to get wrong by hand: vertex work that writes a buffer in every
frame, a buffer read as vertices or draw counts and by the fragments of the same list, a texture drawn layer by layer, and
compute work after the fragments that read the same buffer. No reports, on or off. Against the code as it was before its review:

- *Draw counts*: 24 reports (`VUID-vkCmdPipelineBarrier-dstAccessMask-02816`), the second barrier named reads its stages don't have.
- *Vertex writes*: the layer says nothing, for it doesn't see this one across frames. The count does: 1 barrier held vertex work
  in 12 frames, where 12 do now.
- The other three have no report on either code, so they show that the passes are right, not that the bench would catch a fault.
