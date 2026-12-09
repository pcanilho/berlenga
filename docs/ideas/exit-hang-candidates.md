# Exit hang on the 4090 (dicing launches, 7 Dec): candidates by checkpoint

Symptom (fd7d944c logs): the still is saved and DICE_BENCH printed, then the process never exits; Streamline's
exit-time lines are missing. Only on the 4090 (lavapipe exits cleanly), only some launches (mm=12 exited without
--fixed-fps and hung with it), so timing matters. A --verbose run on a build with the checkpoints below names the
step; this note holds the researched fix for each, so the fix lands as soon as the log is back.

Checkpoints (all print_verbose): Main (finish rendering server, display server, Streamline), RenderingServer
(canvas, rasterizer), RenderForwardClusteredPT (path tracer, raster dice copies, dicer), RenderingDevice (frames in
flight, transfer workers, each resource type freed, driver), and `fence_wait`, which reports every 10 s that a fence
is still unsignaled instead of waiting silently (948afc0480).

| Last line printed | Where it waits | Candidate and fix |
|---|---|---|
| "finalizing, waiting for the frames in flight" plus "fence is still unsignaled" | `_flush_and_stall_for_all_frames` | GPU work that never completes: a submit waiting on a semaphore nobody signals (swapchain acquire after the window is gone, or a DLSS-G/Reflex present hook). Vulkan spec: `vkWaitForFences` with UINT64_MAX never returns if the queue is blocked on an unsignaled wait semaphore; device loss would be reported instead. Fix: at finalize, submit the last frame without the acquire wait (Godot already skips present when the swapchain is gone; check the PT path's extra submits: async compute, transfer workers). |
| "waiting for the transfer workers" | `_wait_for_transfer_workers` | A transfer worker's fence or mutex never released. Fix: same report-and-continue on its fence; check the worker loop. |
| "freeing N left <type> RIDs" and nothing after | `_free_dependencies` | A dependent freed without its links (e.g. a view or a BLAS whose links were edited directly) stays in its parent's set; `while (set.size()) free_rid(first)` then spins for ever. HARDENED (this commit): the loop drops a stale link with an error naming the RID. The error line names the resource kind to fix at its source. |
| "freeing the driver (device)" | `~RenderingDeviceDriverVulkan`: `slShutdown`, then `vkDestroyDevice` | Streamline teardown. NVIDIA-RTX/Streamline issue 138 (Nov 2026, 2.14.1 and 2.14.16, Vulkan, open): `slShutdown` calls through a plugin vtable already unloaded, and a later `slInit` deadlocks on an interposer lock. Streamline Programming Guide 2.14.16 section 2.8: `slFreeResources` per feature and viewport while the device lives, after flushing any command list with a pending `slEvaluateFeature`. We never call `slFreeResources` (only `slShutdown`, after RD freed every texture Streamline was given). Fix: free DLSS / DLSS-RR / DLSS-G resources per viewport when its render buffers go and before RD finalize, after a device wait. A third-party engine fixed the same class of exit fault by shutting Streamline down before destroying the device (prisma-rust/prisma PR 1241, Nov 2026); we already do that. |
| "Main: Streamline and Aftermath freed" | process exit (`ExitProcess`) | Streamline plugins (sl.dlss_g, nvngx_dlssd) releasing objects through modules already unloaded (issue 138 point 3, issue 136). Fix: unload order (keep validation layers and the interposer until after plugin teardown); report to NVIDIA with a generic repro. |

Why dicing: on the 4090 captured surfaces trace cluster BLASes (no cluster extension on lavapipe), and dicing feeds
dice meshes through captures, so dicing launches are the ones with cluster BLAS views, dice buffers and their
dependency links live at exit. That points first at the dependency row, then at Streamline (DLSS-RR runs in every
PT bench).

Sources: Vulkan 1.4 specification (fences, semaphore waits, `vkDestroyDevice` valid usage); NVIDIA Streamline
Programming Guide 2.14.16 (sections 2.8 and 2.15); github.com/NVIDIA-RTX/Streamline/issues/138;
github.com/prisma-rust/prisma/pull/1241.
