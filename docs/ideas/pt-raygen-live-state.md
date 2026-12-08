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

## Next

- Move the three reuse passes into their own raygen shaders (one pipeline holds several raygen groups; the pass picks
  the SBT record), so the trace shader carries none of their 675 k instructions.
- A throwaway build with the passes compiled out (pc-jobs: "Reuse passes compiled out") times the trace pass
  without their code; the split is built only if that is at least 3% faster.
