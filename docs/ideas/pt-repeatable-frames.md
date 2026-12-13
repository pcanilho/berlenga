# Repeatable path traced frames

Status: built (radiance cache resolve pass, light visibility fold). Measured on lavapipe.

## The problem

Two launches of the same still, same settings, same frame count, gave different images:
the shadow rays bench with `--custom --haze` differed by 300 to 370 pixels (about 46 dB) on
vs on, so an on vs off gate at 55.9 dB said nothing. Two caches were read and written in the
same trace dispatch, so a path saw a value from before or after another thread's write,
depending on the GPU's thread order.

1. **Radiance cache** (binding 45). The trace folded last frame's accumulators into each
   cell's running mean (rt_rc_resolve) while other threads already queried the cell, and
   the shiny mark (word 10) was written by paths that read it.
2. **Light visibility memory** (binding 44). Selection read a region's hit rates and its
   visible-light list while shadow rays of the same frame updated them with
   compare-and-swap, and a list handed to another region was cleared mid-trace.

## The technique

Split update from use, the way the reference systems do:

- SHaRC (NVIDIA RTXGI, 2024-2025) runs its cache as an update pass, a resolve pass, then a
  query pass; queries never see a cell being resolved.
- MegaLights (Narkowicz and Costa, SIGGRAPH Advances 2025) writes the visible light hash
  this frame and reads it as history the next frame, with order-free atomic ORs.

Built here:

- The radiance cache resolves in its own dispatch before the trace (RT_LAUNCH_RC_RESOLVE,
  a 256 x 256 raygen launch that returns at once when the cache is off). The shiny mark
  goes to word 11 with atomicMax and is folded into word 10 by the resolve.
- The light visibility memory is only read during a trace. Outcomes go to pending tables:
  per pair two counters (atomicAdd of tries and hits), per list 8 entries where a lit light
  is atomicMax'ed into entry hash(light) % 8. lights_vis_fold(), in the same pre-trace
  dispatch, merges them stamped with the frame that traced them, so the fade is as before.
  A slot or list handed to a new key mid-trace no longer clears anything; readers treat
  pairs and entries older than RT_LIGHT_VIS_STALE as unknown, so the answer is the same
  before and after the hand-over. Buffer 4.25 to 8.25 MiB.

What can still vary: which of two keys wins a hash slot when more than four keys crowd one
probe window. Rare, and only the slot changes, not the value read, unless a key finds no
slot at all.

## Results (lavapipe, 320 x 180, 1 spp, 8 frames, shadow rays bench `--custom --haze`)

| Change | on vs on |
| --- | --- |
| before | 352 px differ |
| radiance cache off | 14 px |
| resolve pass, no haze | 0 and 1 px (was 54) |
| resolve pass, haze | 265 px |
| resolve pass, haze, light visibility memory off | 0 px |
| resolve pass + light visibility fold, haze | 0 px over 3 launches |

The memory still steers selection: memory on vs off differs by 346 px (42.5 dB) after 8
frames, as before the change.

## Sources

- NVIDIA, SHaRC (Spatially Hashed Radiance Cache), RTXGI SDK documentation, update /
  resolve / query passes.
- Narkowicz and Costa, "MegaLights: Stochastic Direct Lighting", SIGGRAPH 2025 Advances in
  Real-Time Rendering (advances.realtimerendering.com/s2025).
