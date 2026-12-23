# Ending paths at the first hit (Russian roulette)

Setting `rendering/pathtracing/russian_roulette_floor`, 1 (off) by default. Bench: `docs/bench/roulette`.

## What others do

- **RTX Remix**: roulette from the first bounce on, with a chance to go on of at least 0.6 there and at most 0.9 after it
  ([settings](https://docs.omniverse.nvidia.com/kit/docs/rtx_remix/latest/docs/runtimeinterface/renderingtab/remix-runtimeinterface-rendering-pathtracing.html)).
- **NVIDIA's Mega Geometry forest demo**: the path's throughput, at least 0.05, from the first bounce on. Every path is
  given a guess of the bounce's light (the sky along it, or a neighbor lit like this surface) and a survivor pays it
  back over its chance: a control variate, so that Ray Reconstruction gets a dense picture instead of rare spikes.
- **Adjoint-driven roulette** (Vorba and Krivanek, SIGGRAPH 2016): the chance follows what the path is expected to add to
  the pixel, not what it carries.
- **Neural roulette** ([NRRS, 2025](https://arxiv.org/abs/2510.07868)): trained per scene for a minute. **Two-level Monte
  Carlo** ([2025](https://arxiv.org/abs/2412.04634)): a learned cache plus a sampled rest; noisier near trees and bushes.
  Neither fits a frame of a moving forest yet.

Ours ended a path after the first hit only below a tenth of its light, so nearly every first bounce was traced.

## What was built

`russian_roulette_survives()` takes a floor. After a surface hit a path goes on with the share of light it carries, at
least with the floor, and never likelier than before. Volume scattering and the paths of `indirect_reuse` keep the old rule.

## What it costs (lavapipe, 1 sample a pixel, 2 bounces, 240x135, before any denoiser)

Noise is the relative mean squared error of one frame against a reference.

| floor | grass: noise | room: noise |
|---|---|---|
| 1 | 1 | 1 |
| 0.6 | 1.5 | 1.6 |
| 0.3 | 2.2 | 2.4 |
| 0.05 to 0.1 | 2.4 | 4 |

At 0.6 about 63% of the room's first bounces go on (measured) and roughly 65% of the grass's (estimate). The noise grows by
about as much as the rays shrink, so it is the trade of fewer samples, not a free gain. The average stays within
0.1% of floor 1 in grass, and within the measurement's 0.2% in the room. Every setting, floor 1 too, is 0.7 to 0.9% brighter than the 64-sample reference; that is older than this change
and its cause is not known.

## Tried and left out

- **The demo's guess**: noise down by at most 7% in grass and 5% in the room. Our sky sample at the first hit already
  brings most of what the guess stands for.
- **The chance by the bounce's estimated share of the pixel** (a cheap adjoint): in grass, at a similar share of paths, no
  better than the throughput (0.41 against 0.41, 0.33 against 0.26); in the room twice as noisy.

## Open

Only the 4090 shows what Ray Reconstruction makes of the extra noise and what the trace saves: at most a third of the
two bounce passes, 12.7 ms in the meadow (A30), so 4 ms. It goes on by default only if stills and moving frames look the same.
