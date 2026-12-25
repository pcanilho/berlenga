# What recording a draw costs the processor

Research note and design, 25 Dec 2026. The valley walk records about 2,400 vertex array binds a frame, and in raster at 60 fps
the processor's share counts. The first idea was to keep whole draws between frames. A profile of where a draw's time
goes changed that plan.

## What others do

- **Unreal** caches mesh draw commands when an object enters the scene and only picks them each frame
  ([Mesh drawing pipeline](https://dev.epicgames.com/documentation/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)). What
  changes sits in buffers, so the command itself does not. The price is invalidation: everything a pass reads while it builds
  a command is a dependency, and state that changes every frame can't be cached.
- **Bevy 0.16** keeps its render world between frames, with changes found per component
  ([release notes](https://bevy.org/news/bevy-0-16/)).
- **HypeHype** (Aaltonen, REAC 2023, [slides](https://enginearchitecture.org/downloads/reac2023_modern_mobile_rendering_at_hypehype.pdf))
  records every draw every frame, quickly: hot and cold data in separate arrays under one handle, a draw of one cache line,
  and no resource state tracked per draw call.
- **Blade** ([Global pass barriers without per-resource tracking](https://huggingface.co/papers/2607.26506.md), July 2026) tracks nothing
  and puts one barrier between passes. Recording 16 passes takes 55 us against 230 us in wgpu, though wgpu also validates.
  On an integrated Radeon 780M, fewer barriers made render passes slower, so it is no free exchange.

## Where the time goes here

Sampled at 1,500 Hz on the render thread in the valley walk (cloud processor, graphics card's work left out). Of the samples
in recording draws, without the pipelines that were compiled meanwhile, 45% are in four small functions, nearly all on
single loads: the processor waits for memory.

| Function | What it waits for |
|---|---|
| `draw_list_bind_vertex_array()` | the lists behind the vertex array, then the state of each buffer |
| `_draw_list_track_uniform_set()` | the state of each resource in the set |
| `buffer_get_dynamic_offsets()` | each vertex buffer, to learn it has no offset per frame |
| `uniform_sets_get_dynamic_offsets()` | each set, to learn it has no such buffer |

A frame of the walk looked up the state of about 26,000 resources: 4,300 vertex buffers, none of which anything had ever
written, 15,500 textures and buffers of materials, and 6,000 buffers of the MultiMeshes.

Kept draws would still need most of these lookups, as the draw graph has to know what each list reads. They would save the
choice of pipeline and variant, about a third of the recording, for a set of invalidation rules that every new per-draw switch
has to keep. So the lookups go first.

## What changed

1. **A vertex buffer made for storage starts untracked when it comes with data**, as index buffers already did. With ray tracing
   supported, every mesh has storage buffers that are only read. The first uniform set that writes one, or the first update,
   still makes it tracked and adds a full synchronization (`_buffer_make_mutable()`).
2. **A uniform set is told to the draw graph once per draw list.** A later bind counts only if its pipeline's vertex work reads
   bindings the graph doesn't know of yet.
3. **Offsets per frame are asked of the driver only for sets and vertex arrays that have such a buffer**, known when they are made.
4. **A vertex array's buffers and offsets sit in one block.**

Barriers, order and commands stay the same. Counters: `draw_vertex_buffers`, `draw_vertex_buffers_tracked`, `draw_sets`,
`draw_sets_repeated`.

**Counted** (cloud, valley walk at 4 m/s, defaults): 7,500 vertex buffers bound a frame, none of them tracked. Of 3,500 uniform sets
bound, 0 to 620 were repeats within their draw list, so point 2 reaches little here.

**Processor time** (same walk, card's work left out, one build that switches between old and new, in turn in one launch; medians, ms):

| | new | old | new | old | new | old |
|---|---|---|---|---|---|---|
| Depth prepass, phase 1 | 1.67 | 2.65 | 1.70 | 2.56 | 1.91 | 2.56 |
| Depth prepass, phase 2 | 1.28 | 2.05 | 1.37 | 1.89 | 1.54 | 1.96 |
| Opaque pass | 1.20 | 1.92 | 1.33 | 1.85 | 1.46 | 1.91 |
| Shadows | 0.87 | 1.19 | 0.78 | 1.11 | 0.90 | 1.21 |
| Render graph, compile and record | 8.75 | 8.73 | 10.10 | 9.70 | 10.00 | 11.08 |

The render graph shows no clear change. Not timed on the 4090, and pictures not compared yet.

## Next

- Textures that were written once, as streamed and baked ones are, stay tracked for good: about 12 in every material set. They
  could lose their tracker after some frames without a write and get it back, with a full synchronization, at the next.
- Then the choice of pipeline and variant, kept per element, if a profile still shows it.
