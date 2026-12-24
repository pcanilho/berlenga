# Variable rate ray tracing for the path tracer (8 Dec 2026)

A fixed sample budget per frame, spent where the reuse has no history and saved where it has a full one. Switch:
`rendering/pathtracing/indirect_reuse_variable_rate` (off), budget
`rendering/pathtracing/indirect_reuse_variable_rate_budget` (samples per pixel on average, default 1.0). It needs
the indirect reuse, 1 sample per pixel and a single band; otherwise it does nothing.

## Sources

- M. Olejnik, "Variable Rate Ray Tracing in Call of Duty: Modern Warfare 4", SIGGRAPH 2026 Advances in Real-Time
  Rendering. Pixels without temporal history are supersampled and settled ones undersampled; the rate is a
  fraction per pixel, decided per frame against blue noise; a load balancer moves rays between buckets so that the
  frame keeps a fixed ray count; temporal gradients raise the rate where lighting changed. Newest source; nothing
  newer on the subject found.
- Background: Jimenez, "Next Generation Post Processing in Call of Duty: Advanced Warfare" (SIGGRAPH 2014),
  interleaved gradient noise; Talbot et al. 2005 (RIS) and Bitterli et al. 2020 (null candidates keep RIS unbiased).

## Design here

- Rate per pixel that takes the diffuse bounce, from its reprojected reservoir (the temporal pass's own lookup): no
  history or a young one, 1; history at the M cap, a rate e under 1 shared by all settled pixels.
- The camera hit is always traced (it writes the reuse's surface); the diffuse bounce only with chance e. A bounce
  not traced is a null candidate and traced candidates' weights are divided by e, so the reservoir stays unbiased;
  the reuse passes fill in the pixel.
- Balancer: one pixel in 16 counts young and settled pixels into the reuse buffer's header (two parities). e comes in
  closed form from last frame's counts so that the mean cost meets the budget. Cost model: a skipped bounce saves
  half a sample (the radiance cache ends most paths at x2). Floor e = 1/8: near 0 a settled pixel's reservoir
  starves (a budget of 0.5 darkened canopy by 15% before the floor). MW4 balances within the frame; a frame's delay
  saves a pass and a barrier.
- Noise: interleaved gradient noise with a per-frame offset (MW4 thresholds blue noise; IGN needs no texture or
  binding).
- Not done: MW4's extra rays where history is missing. Tried: rates up to 4 as extra samples in the pixel's own
  loop. A pixel's extra samples hold its whole warp (MW4 rebalances rays across threads), so a budget of 1 spent
  partly on them cost 25% more trace time, and 1.5 cost 60% more for a 0.7 dB worse night image. Doing it right needs
  a compacted second dispatch (indirect trace) of the pixels without history; worth it only if the 4090 numbers show
  disocclusion noise under RR. MW4's temporal gradients are also not done: the reuse's own history reset already
  makes changed pixels young.

## Results (lavapipe, 480x270, 24 frames, 1 spp, reuse on; trace pass ms, PSNR against 512+ spp references)

| Shot | Reuse on | Variable rate 0.75 | Variable rate 0.625 |
| --- | --- | --- | --- |
| Night street | 128 ms, 27.99 dB | 110 ms, 28.19 dB | 116 ms, 28.01 dB |
| Canopy | 157 ms, 25.59 dB | 144 ms, 25.52 dB | 129 ms, 25.47 dB |
| Night panning, 960x540 at scale 0.5 | 431 ms, 30.86 dB | 435 ms, 30.77 dB | |

Night is the mean of two runs each. Image means match reuse on within 0.1% (no bias); reuse off is byte-identical.
Panning gains nothing: few pixels are settled while the camera moves. Lavapipe timing drifts 10-20%; the 4090 lines in
pc-jobs/next-batch-restir.md decide.

## DLSS Ray Reconstruction

MW4's version feeds its own denoiser, and DLSS RR documents no sparse ray input. (Since then RTXPT 1.9 feeds it one: missing-techniques-dec2026.md,
`bounce_ray_rate`.) Nothing here makes the input
sparse: every pixel traces its camera hit and gets the reuse's full estimate of its bounce every frame, so RR sees the
same dense 1 spp signal; only the number of bounces traced varies (the form RR accepts, docs/ideas/adaptive-vrs.md
"Other passes").
