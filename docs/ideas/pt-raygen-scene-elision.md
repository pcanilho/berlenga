# Path tracer raygen: scene elision of volumes and caustics

## Why the raygen

A ray tracing pipeline runs every shader stage at one register allocation: the largest any of its
programs needs (NVIDIA's OptiX programming guide and its ray tracing best-practices posts: the
heaviest program sets the occupancy of the whole launch, so keep it small). On RADV (navi31 null device, tools/rt_shader_stats)
our raygen is that maximum: 355-367 VGPRs before scheduling against 288-292 for the hit shaders, and the
4090 trace of 8 Dec showed 61% of warp slots empty.

## What the raygen carries

Attribution on the engine's own raygen (forest scene, flags 0x1017f910), recompiled offline from the
SPIR-V debug source with single features stubbed out:

| variant | instr | preVGPR | spilled VGPRs | scratch B | stack B |
|---|---|---|---|---|---|
| as shipped | 272k | 367 | 13.4k | 61952 | 992 |
| caustics off | 212k | 326 | 10.0k | 51456 | 928 |
| volume off | 150k | 339 | 5.1k | 54272 | 784 |
| volume + caustics off | 109k | 325 | 3.4k | 50176 | 720 |

Penumbra, radiance cache, decals, medium probe, inline shadows and texture streaming each changed
nothing measurable. Refraction (-7k instr, preVGPR 304) and light visibility (-4k) are the next
candidates.

## What was built

Two scene-elision bits (spec constant RT_FLAGS, as the material elision bits 11-17):

- RT_FLAG_SCENE_NO_VOLUME (bit 21): no simulated (PhysXFlow3D) or dense (PhysXWaterMist3D) volume was
  published in the last 240 frames (RTVolumes::seen_recently()). rt_volume_enabled() folds to false.
- RT_FLAG_SCENE_NO_CAUSTICS (bit 22): rendering/pathtracing/caustics or refraction is off, or no material
  bounds a medium (the caustics pass's own test). rt_caustics_enabled() folds to false.

Both fold code that the frame would skip at run time anyway, so the image is unchanged. The variant that
leaves nothing out stands by (except on CPU devices), so a fire that starts is traced with its gas from
the frame after it is first published. scene_features.txt records them as "volume" and "caustics" so the
loading prediction keeps them compiled in for scenes that use them.

## On main (24 Dec)

Measured again on today's shaders with the meadow's flags (0x2007610e), navi31:

| variant | instr | preVGPR | spilled VGPRs | scratch B | stack B |
|---|---|---|---|---|---|
| nothing left out | 301k | 413 | 18.4k | 73984 | 1008 |
| no volume | 140k | 371 | 7.0k | 62720 | 752 |
| no caustics | 243k | 343 | 15.1k | 56064 | 928 |
| neither | 100k | 325 | 4.8k | 50688 | 672 |

The base closest hit wants 227, so the raygen still sets the launch's registers. The first build of 9 Dec traced the
meadow in 32.7 ms against 34.0 without it on a 4090 (two launches, indicative).

## Check

- Offline RADV: the numbers above, from the engine source with the new gates (bits clear = identical).
- Lavapipe: shadow_rays with and without rendering/pathtracing/scene_feature_elision, image identical; the
  mist bench keeps the volume variant. 24 Dec, materials bench clearcoat, transmission and water (its caustics stay
  in): identical to the build without it.
- 4090: the trace pass time on the meadow and forest shots, elision on vs off, in one launch.
