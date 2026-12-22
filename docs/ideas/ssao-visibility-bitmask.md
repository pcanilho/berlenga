# SSAO with visibility bitmasks (thin geometry)

Status (22 Dec 2026): on by default since the 4090 line passed (see "RTX 4090" at the end); built 16 Dec, was off by default (`rendering/environment/ssao/visibility_bitmask`, thickness
`rendering/environment/ssao/visibility_bitmask_thickness`, 0.2 m; env `BERLENGA_SSAO_BITMASK=1/0` and
`BERLENGA_SSAO_THICKNESS=metres` override both). 4090 cost line: pc-jobs/next-batch-ssao-vb.md.

## Why

The raster grass near the camera was far lighter than the path tracer with the sun off (grass.md, "Sky light in the
gaps"): the gaps between blades took almost the whole sky. The engine's SSAO (Intel ASSAO) treats every depth sample as
the front of a solid that goes on forever behind it, so it over-occludes behind thin things and, with a falloff to
hide that, under-occludes among them. Grass is nothing but thin things.

## What shipped work does, newest first

- Blender EEVEE Next (4.2, 2024): AO and indirect light from one horizon scan with a thickness per sample
  (Foucault, projects.blender.org PRs 114150, 114259).
- Therrien, Levesque and Gilet, "Screen Space Indirect Lighting with Visibility Bitmask" (2023, arXiv 2301.11376):
  GTAO's horizon scan (Jimenez et al. 2016) with each sample a slab of constant thickness t (front and back angle),
  the slice split into 32 sectors held in one uint, a sector set when at least half covered, AO = 1 - set / 32.
  Constant t (0.2 in their Table 2), optionally growing with distance. Cost on an RTX 2080 at 1080p: GTAO + 0.01-0.02 ms
  (about 15 ALU instructions a sample).
- Unreal's documentation (VSM page, 5.x): contact shadows alone suffice for grass; no thin-geometry AO pass.
- No newer published technique for thin-geometry screen-space AO was found.

## Built

A fourth gather variant of the ASSAO pass (`VISIBILITY_BITMASK` in effects/ssao.glsl), so the deinterleaved depth mips,
the edge-aware blur and the interleave are the existing ones. Per pixel: 1-3 slices (quality), 4-10 steps a side,
interleaved gradient noise on the slice angle and step offset. One change from the paper: the 32 sectors are equal
shares of the slice's cosine-weighted visibility integral (GTAO's arc integral of cos(theta - n) |sin theta|), not equal
angles, so the bit count is the cosine-weighted occlusion and an open slice gives exactly 1. Slices are weighted by the
projected normal's length times the arc, as GTAO. No detail AO (the slabs take the near neighbours) and no importance
map at Ultra (one scan at every quality). The Environment's intensity, power and fade still apply.

## Measured (lavapipe, grass bench meadow 480x270, display-space band means against path traced, main b448f64573 + this)

| raster | far | far hill | mid | near |
|---|---|---|---|---|
| sun in front, ASSAO (Environment default 2 / 1.5) | +3.8% | +1.5% | +16.1% | +30.3% |
| sun in front, bitmask, default 2 / 1.5 | +3.8% | -0.5% | +3.8% | +10.4% |
| sun in front, bitmask, plain 1 / 1 | +3.9% | +1.4% | +15.4% | +29.0% |
| sun off, no SSAO | +1.1% | +5.1% | +31.7% | +48.6% |
| sun off, bitmask plain 1 / 1, t 0.05 / 0.2 / 1.0 | +0.8 / +0.7 / +0.5% | +4.5 / +3.5 / -4.8% | +30 / +24 / +4% | +46 / +36 / +24% |
| sun off, bitmask default 2 / 1.5 | +0.5% | -3.6% | -10.6% | -9.9% |

At the Environment's default strength the bitmask brings the sunlit meadow within 4% at mid range and 10% near
(ASSAO: 16% and 30%), far unchanged; with the sun gone (sky light only) the same strength overshoots by about 10%.
At plain strength (1 / 1, the visibility it measures) it closes only a third of the sky-only gap: what is left is
occlusion by blades the depth buffer never sees (hidden behind the front ones), which the grass's own canopy terms
carry (grass.md). Thickness behaves as the paper says: 0.05 m is ASSAO-like, 1 m darkens the far hill.

## Next

- 4090 cost (job above). Pass: gather within 0.3 ms of ASSAO's at 1440p.
- If it is to be the default for the raster tier: the strength (default vs plain) is a look decision against the path
  tracer, sunlit and sky-lit both; thickness growing with distance (the paper's option) if far slopes darken.

## RTX 4090 (22 Dec, build 891cb8a6): on by default

Grass bench meadow raster, 2560x1440 (DLSS, 853x480 internal), `--fixed-fps 30`, one launch a side (A ASSAO, B bitmask),
last 10 `--gpu-profile` blocks:

- Process SSAO 0.021 ms (A) vs 0.043 ms (B): +0.02 ms, inside the 0.3 ms gate and the paper's figure. GPU frame
  102.72 vs 102.80 ms; frame median 105.00 vs 105.33 ms (noise). Video memory identical (process 2653.1 MB both).
- Image: band means within 0.13/255; the near dense grass bands slightly darker with it on, as intended. No halos or
  banding at 100% crop. Flipped under the standing rule that passed features default on.

