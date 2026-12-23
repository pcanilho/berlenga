# Tiny far instance cull for shadow and bounce rays

Status: off by default (`rendering/pathtracing/tiny_far_cull`). A path traced grass field to the horizon came out about
twice as bright with it on, as if the grass lost its shadows (23 Dec, under test), so the gain below may include missing
shadows. 4090, 2560x1440 at 0.75: valley PT GPU time
80.0 ms against 89.5-90.4 off (five off shots); meadow PT 44.5 / 44.7 ms against 44.3-44.9, no difference.

## Why

Far small instances (stones, shrubs, debris records) cost every shadow and bounce ray a BVH
descent and sometimes a hit-shader call, yet they cover less than a pixel of shadow or indirect
light. Camera rays must still see them (no popping, path tracing must not remove detail).
This sits on top of `offscreen_record_cull`, which already drops off-screen MultiMesh records
below an angle from every ray; this cull keeps on-screen tiny instances for camera rays only.

## Sources (latest first)

- Unreal Engine 5.6/5.7 ray tracing culling (`r.RayTracing.Culling`, docs "Ray Tracing Performance
  Guide" and cvar list): mode 3 (default) culls instances whose projected angle is below
  `r.RayTracing.Culling.Angle` (default 1 degree) OR farther than `Culling.Radius` (300 m), behind
  and in front of the camera, from the ray tracing scene altogether. Uses `tan(angle)` against
  bounds radius over distance. Lossy: 1 degree is about 24 px at 1440p.
- Unity HDRP 2023+ `RayTracingInstanceCullingConfig.minSolidAngle` / per-test sub-masks: same
  idea, with separate tests for shadows vs reflections.
- Lumen hardware ray tracing (UE 5.4+ docs) keeps far small instances out of the HWRT scene and
  relies on distance fields/far field: same rule, coarser.
- NVIDIA RTX best practices (2024/2025): use instance masks to keep per-ray-type geometry sets
  in one TLAS rather than building extra TLASes.

No 2025-2026 talk found that proposes a different rule; all shipped engines use projected size.

## Design

- Projected size test per TLAS entry from its BLAS AABB: radius * stretch < tan * distance, with
  tan = pixels * tan(fovy / 2) / target height (so the threshold is in render pixels) and
  stretch = max over shadowing directional lights of 1 / max(sun height, 0.1), so a low sun's
  long shadow keeps a small caster.
- Hysteresis 1.25x for entries already culled (persistent slots), no per-frame flicker.
- Culled entries keep only a dedicated mask bit (shadow group 5, taken only when the setting is
  on; groups 0-4 then hold the other casters). Camera rays use `RT_VIS_MASK = 0x01 | tiny_bit`, so
  they still hit; shadow, bounce, SSS and fog shadow masks drop `tiny_bit`. No TLAS rebuild, no
  extra TLAS, no shader variant: the bit travels in the second byte of `RT_PARAM_SELF_SHADOW_MASK`.
- Only opaque lane entries (VIS without TRANSPARENT) with a valid BLAS. Persistent slots push
  changes through `changed_tlas`; the global key hashes the setting.
- Off: masks unchanged, byte-identical images.
- `RT_TINY_FAR_CULL_STATS=1` prints `RT_TINY_FAR_CULL entries= culled= stretch=` every 8 frames.

## Lavapipe checks (cloud, no GPU)

- Materials bench (6 scenes, 320x180, 4 spp, 24 frames): off and on byte-identical to main.
- shadow_rays forest: 4001 entries, 0 culled at 4 px (smallest r/d 0.076): identical.
- Throwaway stones scene (3000 stones 2-300 m, 20 degree sun, 640x360, 64 spp):

| pixels | culled | px changed | max diff | PSNR |
|---|---|---|---|---|
| 0.5 | 0 | 0 | 0 | identical |
| 2 | 0 | 0 | 0 | identical |
| 4 | 219 | 2 | 1/255 | 100.5 dB |
| 8 | 1235 | 44 | 2/255 | 86.5 dB |

Default 4 px: at noise level. Speed is only measurable on the 4090.

## Caveats

- Point and spot light shadows are not stretched (only the sun); a tiny far caster near a lamp
  loses its lamp shadow. Lamps are near the camera in practice.
- An emissive tiny instance loses the BSDF-sampled share of MIS (light sampling still reaches it).
- Below the strict sub-pixel threshold little is culled; the gain depends on the scene.

## 4090 lines

pc-jobs/next-batch-tiny-far-cull.md: meadow and valley in-launch A/B off / 2 / 4 / 8 px, trace ms,
culled count, 100% crops vs off. Default on needs Paulo's card after those numbers.
