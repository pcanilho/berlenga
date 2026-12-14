# Path tracer raygen: live state and spills (8 Dec 2026)

The register survey (docs/ideas/pt-register-survey.md, on the inline shadows branch) found the raygen the largest
shader. This note records what holds values live across its traces and what was cut, measured the same way.

## Sources

- NVIDIA, "Path tracing optimization in Indiana Jones: shader execution reordering and live state reductions"
  (developer.nvidia.com, 2025). Values declared before a `traceRay` and used after it are saved to memory and
  restored around the call. Cuts there: a path loop that always ran once made a branch (72 B), radiance and
  throughput in fp16, 16-bit bounce counters, the bounce direction packed in one word, demodulation moved to a later
  pass. TraceMain's spilled live state went from 222 to 84 B and from 3.63 to 3.08 ms (RTX 5080, SER on).
- NVIDIA SHaRC (Spatial-Hash-Radiance-Cache, include/SharcCommon.h, 2025): a training path keeps one cache index
  and one weight (fp16 with SHARC_USE_FP16) per vertex, `SharcState`, and no position or normal.
- No 2026 talk on live state found beyond these; RTX Mega Geometry and SER material is about traversal and
  reordering, not raygen state.

## Measuring

tools/rt_shader_stats (inline shadows branch) builds the pipeline for RDNA3 on Mesa's RADV null device. It now takes
`RT_FLAGS=0x...`, the path tracer's specialization constant 0, as the engine sets it. The survey ran with 0, which
folds Ray Reconstruction, fog, sky NEE and both reuses out of the shader. Showcase room dump, raygen:

| Flags | Instructions | Spilled VGPRs | Scratch (B) | VGPRs before scheduling |
| --- | --- | --- | --- | --- |
| 0 (survey) | 300 k | 17.9 k | 74 496 | 414 |
| RR + fog + sky NEE (0x40006) | 300 k | 17.1 k | 73 472 | 410 |
| + indirect and light reuse (0x40606) | 1 142 k | 69.3 k | 128 000 | 621 |
| same, reuse passes removed (test only) | 466 k | 29.8 k | 124 672 | 608 |

With indirect reuse on, the three reuse passes (inlined in the same raygen, selected by the push constant's `pass`)
add 675 k instructions, and the trace's own capture state adds 51 KB of scratch.

## Cuts (no visual change)

1. The fresh reservoir's chosen candidate (33 values, live across every trace of every sample) waits in this frame's
   reservoir slot (`rt_ir_fresh_keep()`); only w_sum, its target and the count stay in registers.
2. Radiance cache training records keep the cell key (`rt_rc_key()` at the vertex) instead of position and normal,
   as SHaRC keeps an index; the fog correction l = (L - fog) / a is folded into the record when it is made (radiance
   before + throughput * fog, throughput * a), so the record needs no position at the end.
3. The hybrid capture (x2's light, x3, its normal, the direction, radiance and throughput at the second bounce: 18
   values) waits in the pixel's temporal slot, which nothing reads before the temporal pass writes it.
4. The view matrix and the camera ray are rebuilt from the scene data where used (`rt_inv_view()`,
   `rt_camera_ray()`), not held across the traces.
5. The reuse capture's bounce direction and x2 normal are packed as the reservoir stores them.
6. Throughputs held across traces in fp16 (cache records, reuse capture), as Indiana Jones and SHaRC do; a cache
   record whose throughput is under fp16's smallest normal value (6.1e-5) does not train, since dividing by a
   rounded subnormal would amplify the error.

| Raygen | Scratch (B) | VGPRs before scheduling |
| --- | --- | --- |
| RR + fog + sky NEE, before | 73 472 | 410 |
| after (cuts 1-5) | 60 416 | 360 |
| after cut 6 | 58 368 | 352 |
| + both reuses, before | 128 000 | 621 |
| after (cuts 1-5) | 83 712 | 449 |
| after cut 6 | 81 664 | 439 |

Checks (lavapipe, 480x270): reuse and cache off byte-identical; default room, fogged room, night with reuse and the
metal room with Enhanced hybrids (every-bounce cache off) within run-to-run noise of the previous build; 64 spp
means unchanged.

## Reuse passes in their own variant (8 Dec)

The three reuse passes now run in a pipeline variant of their own, RT_FLAG_IR_PASSES (RT_FLAGS bit 19), instead of
inside the trace's raygen behind the push constant's `pass`. Whether a launch is the trace is then a specialization
constant (RT_IN_TRACE), so the trace variant folds the passes and the hit shaders' replay branches out, and the pass
variant folds the trace out. render_forward_clustered_pt.cpp requests the pass variant beside the trace's every frame
reuse is on; until it is built the frame traces without reuse if that variant is ready, otherwise raster. Start-up
warms its GLSL with the predicted variants.

This is a variant rather than three raygen groups in one pipeline (the plan above): no change to pipeline creation or
the SBT, and the hit shaders of each variant keep only their side. The price is a second set of hit groups to compile
while reuse is on (about 35 s cold on the 4090 for the reuse variants on 8 Dec, warmed at start-up).

RADV null device, showcase room dump, raygen, the same source:

| Variant | Instructions | Spilled VGPRs | Scratch (B) | VGPRs before scheduling |
| --- | --- | --- | --- | --- |
| reuse on, before (0x40606) | 1 133 k | 67.3 k | 89 344 | 471 |
| reuse on, trace (0x40606) | 460 k | 28.6 k | 89 344 | 471 |
| reuse on, passes (0xC0606) | 668 k | 36.4 k | 63 232 | 376 |
| reuse off (0x40006) | 297 k | 16.1 k | 61 952 | 363 |

The trace's scratch is unchanged: its peak live state is the trace's own capture state, not the passes'. Lavapipe:
reuse off byte-identical; night with reuse within noise of the previous build (28.17 vs 28.16 dB). Whether the
trace pass is faster on the 4090 (8 Dec meadow: 36.9 ms on vs 34.5 off at scale 0.5) needs the PC.

## The trace with reuse down to reuse off's registers (9 Dec)

Two cuts in the trace variant (reuse on, one sample a pixel), RADV null device, showcase room, raygen:

| Trace variant (0x40606) | Instructions | Spilled VGPRs | Scratch (B) | VGPRs before scheduling |
| --- | --- | --- | --- | --- |
| f3a064f2 | 460 k | 28.6 k | 89 344 | 471 |
| per-sample state in the record | 456 k | 28.2 k | 81 408 | 440 |
| candidates built in the temporal pass | 322 k | 17.0 k | 65 536 | 375 |
| reuse off (0x40006), for scale | 297 k | 16.1 k | 61 952 | 363 |

1. x1, the light and throughput after it, the bounce's direction, x2 and its normal were registers live across every
   later trace of the path. They now wait in the pixel's record (words 30-42; the record grows from 30 to 43 uints,
   52 bytes a pixel, 48 MB at 1280x720), written once and read once by the same invocation: NVIDIA's guidance is to
   keep state live across TraceRay small (RTX best practices), the cut Indiana Jones made for its live state.
2. With one sample a pixel (sample mode 0, a specialization constant) the trace no longer makes the reuse's
   candidates: it leaves the sample in the record (rt_ir_defer()) and the temporal pass makes them
   (rt_ir_build_deferred()), the same calls with the same random numbers in the same order, so the trace's raygen
   holds none of the candidates' BSDF and target code. Several samples a pixel keep the old path.

Checks (lavapipe, 480x270): reuse off byte-identical; with reuse, night 28.12 dB (28.14 before), canopy 25.55
(25.55), metal room 21.74 (21.75), Enhanced with hybrids 24.71 (24.71), swaying backlit canopy floor 60 (60).

## The pass variant without hybrid replay (9 Dec)

The reuse passes' variant compiled the hybrid shift's replay (hit shaders that shade x2 again from the segment
stream) whether or not anything could use it. Hybrids only exist with Enhanced reuse on and path guiding off
(default off), so the pass variant now takes a second flag, bit 27 (RT_IR_PASS_HYBRID; since the 9 Dec main merge replaced by RT_FLAG_IR_ENHANCED, because hit stages are specialized without the sample-mode bits; a sample-mode bit the pass
variant never reads), set by SceneShaderRaytracing::ir_pass_flags() only then. Without it rt_pt_replaying() and the
hybrid branches of the shift fold out.

| Pass variant | Instructions | VGPRs before scheduling | Scratch (B) |
| --- | --- | --- | --- |
| before (replay always in) | 808 k | 370 | 62 k |
| no hybrid (default) | 538 k | 368 | 61 k |
| with hybrid (Enhanced on) | 808 k | 370 | 62 k |

Registers already match the reuse-off trace (363); what is left on RDNA is mostly traversal, which RADV inlines at
every traceRay call site of the temporal combine (visibility, probes, shifts). NVIDIA keeps one traversal, so the
RADV instruction count overstates the 4090's cost here; the meadow per-pass timestamps decide whether more is needed.

Lavapipe note: a specialization-constant expression joining two tests with || (or a ternary) made the ray tracing
pipeline fail to link (VkResult -13). Every such macro is one comparison of a masked value.

Checks (lavapipe, 480x270): reuse off byte-identical; night 28.13 dB, canopy 25.55, metal Enhanced with hybrids
24.71, night at 2 samples a pixel 26.86 (26.88 before).

## Enhanced folded out of the trace when it is off (9 Dec)

4090 meadow on a8a59ab5 (RR 0.333): trace pass 8.53 ms with reuse off, 9.30 with it on (+0.77). After the raygen cuts
above, the hit shader was the larger growth: 208k RADV instructions with reuse off, 273k with it on, spills 12.3k to
17.6k. Folding each piece out in turn (throwaway spec-constant bits, RT_FLAGS of the trace with reuse on):

| Folded out | Closest hit instructions | Spilled VGPRs |
| --- | --- | --- |
| nothing (reuse on) | 274 k | 17.9 k |
| Enhanced rules and hybrid shift (off at runtime by default) | 230 k | 14.9 k |
| the camera hit's record (rt_pt_x1_record) | 262 k | 15.1 k |
| path guiding (off by default) | 274 k | 17.9 k |
| the camera hit's light deferral | 274 k | 17.9 k |
| reuse off, for scale | 208 k | 12.3 k |

A merged light-sampling function (one inlined copy for the camera hit's two-group sampling and the usual one) changed
nothing: the compiler already shared it, so it was dropped.

indirect_reuse_enhanced now also keys the pipeline variant (RT_FLAG_IR_ENHANCED, bit 24), and rt_ir_enhanced() tests
it first, so with Enhanced off (the default) everything behind it folds away in the trace and in the reuse passes:

| Variant | Closest hit | Spills | Raygen | VGPRs before scheduling |
| --- | --- | --- | --- | --- |
| trace, reuse on, before | 273 k | 17.6 k | 322 k | 375 |
| trace, reuse on, now | 229 k | 14.6 k | 321 k | 375 |
| trace, reuse off | 208 k | 12.3 k | 296 k | 363 |
| reuse passes, before | 268 k | 17.1 k | 538 k | 368 |
| reuse passes, now | 224 k | 14.1 k | 521 k | 340 |

Checks (lavapipe, 480x270): reuse off byte-identical; night 28.13 dB (28.14 before), canopy 25.55 (25.56), metal
room with Enhanced on 24.67 (24.70); reuse-on runs differ run to run by about that much.

## Reservoirs and records word-major (9 Dec)

4090 meadow d5117884 (RR 0.333): trace pass 8.24 / 7.97 ms with reuse off, 9.22 ms with it on, after 663ac462. Each
pixel's trace writes about 50 words of reservoir and record, each a separate scalar store. With the words of one pixel
side by side (13 and 43 uints), the 32 lanes of a store land 52 or 172 bytes apart: one memory sector a lane where a
contiguous store needs four. RTXDI keeps one reservoir per pixel in screen-sized arrays (block-linear) for this
(NVIDIA-RTX/RTXDI Doc/Integration.md). The per-pixel words are now word-major: word k of every pixel side by side.

The code keeps addressing them as before through virtual bases (rt_ir_base(), rt_ir_record_base(): a bit tag and a
power-of-two stride), and every access goes through rt_ir_phys(), which maps the reservoir and record regions and leaves
the header, pair visibility, tables and remap words where they were. The buffer's size does not change.

RADV (trace with reuse, 0x40606): raygen 321k -> 359k instructions (the address multiply-adds in each resume segment),
VGPRs 375 (unchanged), spills 16.8k -> 17.5k; closest hit unchanged. Lavapipe can not time a memory layout (CPU
caches, 4 profile blocks a run vary by 15%), so the 4090 trace pass decides; revert if it is not faster.
Checks: reuse off byte-identical; night 28.11 / 28.13 dB (28.15 before), canopy 25.55, metal Enhanced 24.70.

## Next

- Done above as a variant. The throwaway build is no longer needed: the meadow A/B times the trace pass on the split
  build against reuse off in the same launch.
