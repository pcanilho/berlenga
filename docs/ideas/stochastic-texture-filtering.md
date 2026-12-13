# Stochastic texture filtering

Plan and state note, 6 Dec 2026. Survey item "stochastic texture filtering" (one of the quick wins ranked above
terrain virtual texturing). Owner: the optimisation thread.

## Sources, newest first

- NVIDIA RTX Texture Filtering 1.3 (RTX Kit, October 2026): ships Collaborative Texture Filtering as a library for
  magnification. Our ground reads are minified or near 1:1 at the views that cost (hex tiles of 1.3-4 m scans seen
  from 2 m up), where CTF falls back to one tap: it waits until a close-up view shows magnification noise.
- Lee, Zeichner, Li (Disney), "A Texture Streaming Pipeline for Real-Time GPU Ray Tracing", SIGGRAPH 2025 talk:
  one-tap STF in a real-time path tracer, so tiles need no filter borders.
- Akenine-Moller, Ebelin, Pharr, Wronski, "Collaborative Texture Filtering", HPG 2025. Each wave works out the
  texels its pixels need and each lane reads at most one, shared with wave intrinsics. Perfect bilinear filtering
  from 1.59x magnification up; 8.4 us per megapixel on an RTX 5090 (Mask, C). Magnification only.
- Wronski, Pharr, Akenine-Moller, "Improved Stochastic Texture Filtering Through Sample Reuse", 2025
  (arXiv 2504.05562). One-tap STF plus a weighted-importance average of neighbouring lanes' texels: over 10 dB
  better than one tap, 0.04 to 0.14 ms at 4K on a 4090. Works with DLSS DLAA; TAA keeps some noise.
- Pharr, Wronski, Salvi, Fajardo, "Filtering After Shading With Stochastic Texture Filtering", I3D 2024. The base
  method: a weighted sum of texture reads, F = sum w_i t_i (eq. 4), is estimated without bias by the one read t_j
  chosen with probability w_j (eq. 5). One uniform number serves several choices: inside the chosen interval it is
  rescaled to [0, 1) for the next one (eq. 6). DLSS integrates the result over frames; they use spatiotemporal blue
  noise. For minification they keep MIP selection (a hybrid), which is what we do: every chosen read is still a
  hardware trilinear and anisotropic read.
- No shipped game has published its use yet (checked again 13 Dec 2026).

## Where it pays here

TerrainMaterial3D is the largest measured raster cost (about 97 of 194 ms at the landscape S1 view on the 4090),
and the same code runs in the path tracer's hit shaders. Every scan read in it is a weighted sum twice over:

- hex tiling (Mikkelsen 2022): up to three rotated tiles, 1.95 reads on average after the 1% cut;
- projections on steep ground: up to four planes (multiplanar) or two (biplanar), each weighted;
- per map: albedo, roughness and normal, then the rock layer's macro copy of albedo and normal again.

On a cliff that is up to 4 planes x 2 tiles x 3 maps = 24 reads for one layer's colour, 40 with the macro copy.
With STF it is 3 (5 with macro): one plane and one tile, chosen by their weights, the same choice for every map of
the layer so albedo, roughness and normal stay from the same texel area.

The height reads stay deterministic. They decide the height blend between layers (Mishkinis 2013), which is a max
and a threshold, not a weighted sum: a stochastic height there would average to a softer transition, not the same
one. Choosing one layer per pixel for the colour (after the heights decide the weights) is the next step; it needs
the layer functions split into a height part and a colour part.

## What is built (13 Dec: on current main as one commit, PR from claude/project-thread-7hqm9x)

- Engine: spatial shader built-ins `STOCHASTIC_FILTERING` (bool, every function) and `STOCHASTIC_RANDOM` (float in
  [0, 1), fragment).
  - Forward+: true when `rendering/textures/stochastic_filtering` is on (default) and the view has a temporal
    resolve (TAA, FSR 2, MetalFX temporal, DLSS or DLAA). Never in shadow passes, reflection probes or the material
    bake path. Scene data flag bit 16; bit 15 is the terrain virtual texture's bake pass.
  - Random number: interleaved gradient noise (Jimenez 2014) shifted 5.588238 pixels a frame over 64 frames, as
    Unreal's TAA does. Spatiotemporal blue noise (Wolfe et al. 2022) is the better source the papers use; it is the
    first refinement if the 4090 crops show residual noise.
  - Path tracer: true whenever the setting is on (read when the hit shaders are built). The random number is a PCG
    hash of the path's random state, which is not advanced, so the path's own samples are unchanged.
  - Mobile and Compatibility: always false.
- TerrainMaterial3D: `tm_pick4` (eq. 5 and 6) picks the projection for the colour reads; `tm_hex` takes the
  rescaled number and reads one tile. The macro copy picks its own plane with the number turned by the golden ratio.
  Bakes (the virtual texture's pages) see false and keep the full blend.

## Checks

- Off: `--set=rendering/textures/stochastic_filtering=false` (or no temporal resolve) must give the frame of main,
  pixel for pixel: every choice is skipped by a negative random number.
- Raster on, TAA: converged frame against off at 100% crops, 45 dB on the worst 256 px tile (perf_gate), after
  enough frames for TAA to settle (64).
- Path traced on: the 16 spp still against off; the difference must be noise of the same size as two off stills'
  difference.
- 4090: S1 raster and PT A/B, perf_gate, both with DLSS (the realtime mode).

## Why it waited (13 Dec)

The 7 Dec valley A/B ran when the S1 frame was main-thread bound (about 400 ms of CPU against 95 ms of GPU), so the
frame time could not show the saving. Since then the valley's main thread is about 7.6 ms (headless, 9 Dec), and the
4090 line judges the bench's GPU time (gpu_ms, perf_gate) rather than the frame time: S1 raster with DLSS and the
path traced S1, setting on and off in separate launches (the path tracer reads it at shader build), VT off.
