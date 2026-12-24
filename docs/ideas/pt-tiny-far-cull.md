# Tiny far instance cull for shadow and bounce rays

Status: on by default since 23 Dec (`rendering/pathtracing/tiny_far_cull`). 4090, 2560x1440 at 0.75: valley PT GPU time
80.0 ms against 89.5-90.4 off (five off shots); meadow PT 44.5 / 44.7 ms against 44.3-44.9, no difference. Those runs measured the wrong size for some entries (next
section), so that gain doesn't count. Counted on the 4090 with
the fix (23 Dec): the valley moves 1 of about 3,400 entries to the lane and the meadow 0 of 30,023, so neither gains or loses; the open world
bench moves 9,259 of 11,761. It pays only where many small objects stand far away as entries of their own.

## Fixed 23 Dec: merged copies counted as one copy

The size came from the row's `aabb_*`, which is the vertex decode range: right for one compressed mesh, but a merged
MultiMesh kept one copy's box at the node's origin, a mesh that isn't compressed a 1 m box, and a mesh of several
surfaces its first surface's. A field or a tree's merged leaves with its origin far away went to the camera-only lane
whole and threw no shadow, near blades too (grass bench, view to the horizon: the ground came out twice as bright).
Every TLAS entry now carries the bounds of its whole BLAS (`RTInstanceBounds`), and one without bounds is never tiny.
`offscreen_record_cull` and `mesh_lod_per_record` read the mesh's own box for the same reason.
Checked on lavapipe: that grass view has the same brightness on and off in every band (nearest rows 23.4 against 23.6; 44.5 before the
fix), and the open world bench moves 9,259 of 11,761 entries to the lane with 79 of 129,600 pixels more than 2/255 apart (58 dB).

## Fixed 24 Dec: copies entered by the GPU were never tiny

The size test reads the entries the CPU writes. Copies of a MultiMesh that `gpu_tlas_records` enters kept their own
mask, so far leaves stayed in every shadow and bounce ray. `multimesh_tlas_records.glsl` now runs the same test per copy
(`tiny_mask_word`, `tiny_eye`), without the hysteresis of kept entries. Rest variants of grass tiles are not tested.
Found by persistent_mm `--scene=moving --fall --gpu-records=on|off`: 16 of 14,400 pixels differed, now none.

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

- Projected size test per TLAS entry from its whole BLAS's bounds: radius * stretch < tan * distance, with
  tan = pixels * tan(fovy / 2) / target height (so the threshold is in render pixels) and
  stretch = max over shadowing directional lights of 1 / max(sun height, 0.1), so a low sun's
  long shadow keeps a small caster.
- Hysteresis 1.25x for entries already culled (persistent slots), no per-frame flicker.
- Culled entries keep only a dedicated mask bit (shadow group 5, taken only when the setting is
  on, and given back in a frame whose casters need all six groups: right shadows come first; with
  persistent slots until their next reset, and there one group is always the self-shadowing casters'). Camera rays use `RT_VIS_MASK = 0x01 | tiny_bit`, so
  they still hit; shadow, bounce, SSS and fog shadow masks drop `tiny_bit`. No TLAS rebuild, no
  extra TLAS, no shader variant: the bit travels in the second byte of `RT_PARAM_SELF_SHADOW_MASK`.
- An entry has the lane's mask only while the TLAS is built (`RTTinyLane`) and its own again after it. Until 24 Dec the
  slots kept the lane's mask between frames, and one that was given a new BLAS, or that a new trace origin moved, lost
  track of its own: it threw no shadow again, however close the camera came.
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
