# Barrier load: naming what runs outside labels, counting levels

Trigger: 9 Dec Nsight (nsight10_s1_pt, build 1a71b98d): valley S1 PT has 607 graph levels a frame. From L357 to
L512, before "Render Setup", about 150 unlabelled levels alternate Copy (~0.001 ms) and Compute (~0.005 ms). Each
level is a barrier, and on NVIDIA a wait for idle, so the cost is the drained SMs, not the work.

## Research (latest first)

- "Global Pass Barriers Without Per-Resource RHI Tracking: A Cross-Vendor Study with Blade" (2026): one global
  memory barrier per pass boundary instead of per-resource tracking. On GPU time, barrier PLACEMENT mattered
  most: removing redundant barriers between independent compute passes cut the span by about 29-32% on two
  discrete GPUs (it reversed on one integrated GPU). So the aim is fewer barrier points between independent work.
- Vulkan tutorial, "Barrier Batching: Consolidating Your Synchronization" (Khronos, 2025-26): put all barriers
  between two passes in one call, and order independent work so that it shares the barrier.
- UE5 RDG: barriers are batched per pass (FRDGBarrierBatchBegin/End). Pass parameters are allocated per pass
  (GraphBuilder.AllocParameters), so a pass never rewrites a constant buffer that an earlier pass still reads.
  A shared parameter buffer rewritten before every dispatch is exactly what makes a copy/compute ping-pong (the
  copy has to wait for the dispatch that reads the old data).
- AMD, "Breaking Down Barriers" (GDC 2019) and NVIDIA "Vulkan Dos and Don'ts": avoid many small dispatches each
  behind a barrier. Batch them into one dispatch, or interleave independent chains so they share levels.

## Done (this change)

- With GPU markers on (`--gpu-markers`), commands recorded outside every label are named: compute lists after
  their shader ("Unlabelled compute (<shader>)"), buffer updates, copies and clears after their buffer's debug
  name ("Unlabelled copy (<name>)", or plain "Unlabelled copy"). Before this, naming only started after the
  frame's first label, so work recorded before Render Setup (node and module updates) stayed "Command Graph".
- `RD_GRAPH_STATS=1` prints "Render graph barriers:", every 120 frames: levels per frame, full barriers, and
  copy/compute ping-pongs (a copy-only level next to a compute-only one), as means and maxima. Track it per scene.

## Owner (to confirm on the PC)

Strongest suspect: the river's `WaterSolverGPU` shallow-water step (modules/water/water_solver.cpp).
For each physics tick it rewrites `buf_params` (dt, pass 0), dispatches, rewrites `buf_params` (pass 1) and
dispatches again: two ping-pongs a tick, and physics catch-up runs several ticks a frame. The fix, by its owner:
- pass index and dt as push constants, or one params array uploaded once per call and indexed per dispatch,
  so no copy sits between the dispatches;
- several water bodies' chains interleaved per tick, so they share levels.
VT page bakes, Flow and BLAS builds are already labelled ("Flow ...", "Main / ..." in the trace).

## Engine switches (13 Dec)

The 9 Dec 4090 traces (nsight10, build d5117884) count the front end's go-idles and subchannel switches per range.
The two track each other almost one for one: meadow PT 161 go-idles and 141 switches, meadow raster 376 and 322,
S1 PT 562 and 601, sea PT 132 and 129. Most waits for idle in our frames are engine changes, not barriers alone.

### Research (latest first)

- Nsight Graphics GPU Trace (2025.5 user guide): when a queue changes work type (a draw, then a dispatch) the
  hardware may insert an implicit barrier, a subchannel switch: a pipeline flush and a wait for idle at the front
  end, which blocks parallel work across it. Ampere and Ada (the 4090) have it; on Blackwell, 3D to compute switches
  no longer happen.
- NVIDIA, Advanced API Performance: Async Compute and Overlap: a switch between graphics, compute or copy work on one
  queue triggers a WFI that drains every warp on the queue; "back-to-back mixing of draw, dispatch, and copy calls on
  the same queue" is listed as a common WFI source; fill unavoidable gaps with async compute.
- Vulkan tutorial, Barrier Batching (Khronos, 2025-26), and the 2026 Blade global-barrier study above: order
  independent work so it shares synchronisation points.
- UE5 RDG compiles passes in submission order and only merges barriers; it does not reorder by engine. Godot's graph
  already sorts each level by command type and starts a level with the type the previous one ended on (a greedy,
  level by level).

### What changed

`rendering/rendering_device/engine_order` (on; `RD_ENGINE_ORDER=0/1`). Commands of one level are independent, so any
order inside a level is valid. Each command gets an engine class (copy: buffer and texture copies, updates, resolves,
and clears where the driver clears with the copy engine; graphics: draw lists; compute: dispatches, ray tracing and
acceleration structure builds; callback: driver callbacks such as DLSS). The graph now picks, over the whole frame,
the order of each level's classes that changes class the fewest times: a shortest path over the levels whose state
is the class the previous level ended on (at most 24 orders a level). The greedy could not look ahead: a level with
draws and dispatches after one ending on draws put draws first, even when the next level was all draws. Inside a
class the type order stays. When async fill re-levels a planned frame, the new levels are ordered again.

`RD_GRAPH_STATS=1` adds "engine switches" per frame, with the count the type order would have given in the same frame.

The boot splash's live mark (#456) rendered a full forward frame (light cluster, pre-pass, opaque, MSAA resolve,
tonemap: about 11 graph levels) every frame of the splash. After the light sweep nothing in its view moves, so it
draws once more and keeps that frame for the crossfade. (The trace's splash at frame 249 was the frozen bench clock,
fixed on main by a6e47239; the far colour bake's sky by b545772e.)

## A buffer used two ways in one list (23 Dec)

A list binds a buffer as storage and also takes its indirect arguments from it: the dicing's counters, the software
raster's cluster list, the geometry pages' segments, the block-sparse fluid's block list. The graph keeps one usage per
resource and list, the first, and dropped the second without a word outside dev builds. The barrier before the list
then named the indirect stage but only shader reads and writes, so the counts the pass before had just written were not
made visible to the dispatch that takes them (Vulkan specification, "Synchronization and Cache Control": a write is
visible only to the accesses in the second scope; INDIRECT_COMMAND_READ is the one for indirect arguments). Printed
from the dicing: stages 0x2802, access 0x60 before, 0x61 after.

The list now keeps the write as the tracked usage and adds the other read's access to its barrier
(`join_buffer_usages()`). lavapipe reads through one coherent memory and shows no difference. Whether this is what
left out ground on the 4090 with relief on is for a run there to say.
