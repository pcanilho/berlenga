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

Strongest suspect: the river's `WaterSolverGPU` shallow-water step (modules/godot_physx/water/water_solver.cpp).
For each physics tick it rewrites `buf_params` (dt, pass 0), dispatches, rewrites `buf_params` (pass 1) and
dispatches again: two ping-pongs a tick, and physics catch-up runs several ticks a frame. The fix, by its owner:
- pass index and dt as push constants, or one params array uploaded once per call and indexed per dispatch,
  so no copy sits between the dispatches;
- several water bodies' chains interleaved per tick, so they share levels.
VT page bakes, Flow and BLAS builds are already labelled ("Flow ...", "Main / ..." in the trace).
