# Path tracer raygen: scene elision of gas, water, caustics and skin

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
  published in the last five minutes (RTVolumes::seen_recently(), ELISION_WINDOW_USEC). rt_volume_enabled() folds to false.
- RT_FLAG_SCENE_NO_MEDIA (bit 22): rendering/pathtracing/refraction is off, or no material bounds a medium. The
  camera's medium probe, the segments in water with their light and scattering, and the caustics fold. (On 9 Dec this
  bit covered the caustics alone.)
- RT_FLAG_SCENE_NO_HAIR (bit 17, there before) now also asks that no material scatters light below its surface:
  rt_sss_walk() and the entry into it fold. Skin comes with hair, and no other bit of the variant key is free.

Gas or water that was really there stays compiled in for five minutes after it goes: an unused variant is freed after
20 s, so smoke or water that comes and goes would build its variant each time. A custom shader that is only not known
yet keeps the code in for as long as it is unknown, no longer.

The hit shaders read the same RT_FLAGS (shadows through gas, refraction, photons), so each new variant compiles every
material's hit groups again, not the raygen alone.

A custom shader's text is searched for TRANSMISSION with IOR, and SSS_STRENGTH, when it is set
(MaterialStorage::material_get_rt_named_features_in_use()): water with its own shader is known in the frame it arrives.
Found only once its hit group was made, it was drawn opaque white for two frames.

The caustics keep their state only while the traced variant holds the photons: a water material may be found after the
frame picked its variant, and a map slot that turns without its photon pass is not cleared (seen as one frame 29% too
bright). Ray-traced GI keeps gas and water compiled in: no complete variant stands by there.

Both fold code that the frame would skip at run time anyway, so the image is unchanged. The variant that
leaves nothing out stands by (except on CPU devices), so a fire that starts is traced with its gas from
the frame after it is first published. scene_features.txt records them as "volume", "media" and "hair" so the
loading prediction keeps them compiled in for scenes that use them.

## On main (24 Dec)

Measured again on today's shaders with the meadow's flags, navi31, one block cut at a time from the raygen without gas
and caustics (100k instructions, 325 preVGPR, 4.8k spilled):

| cut | instr | preVGPR | spilled VGPRs | scratch B |
|---|---|---|---|---|
| media (water) | 52k | 305 | 2.6k | 45312 |
| subsurface scattering | 68k | 276 | 1.7k | 37888 |
| traced haze | 70k | 271 | 2.7k | 36864 |
| radiance cache training records | 65k | 263 | 2.1k | 34560 |
| transparency peeling | 84k | 330 | 3.6k | 51968 |
| media + subsurface | 28k | 247 | 0.5k | 33536 |
| media + subsurface + haze | 12k | 215 | 0.2k | 21760 |
| media + subsurface + training records | 19k | 184 | 0.2k | 15616 |

As built:

| scene has | instr | preVGPR | spilled VGPRs | scratch B | stack B |
|---|---|---|---|---|---|
| everything, before the change | 301k | 413 | 18.4k | 73984 | 1008 |
| water, no gas | 98k | 288 | 2.4k | 43008 | 592 |
| hair or skin, no gas or water | 52k | 305 | 2.6k | 45312 | 608 |
| none (the meadow) | 28k | 247 | 0.5k | 33536 | 496 |

The base closest hit wants 223, so the raygen no longer stands far above it. Haze stays in: the weather turns it on
and off, and a variant change compiles. The training records are next. RADV's counts are not NVIDIA's; the first build
of 9 Dec, gas and caustics only, traced the meadow in 32.7 ms against 34.0 without it on a 4090 (two launches,
indicative).

## The training records, out of the registers

Pixels that train the radiance cache (one in 16 with every bounce, `RT_RC_TRAIN_EVERY_ALL`) keep up to four records,
24 bytes each, until their path ends. As arrays in the raygen they were live across every trace of every path. Now a
path writes them to memory as it makes them, and reads them once at its end. The path core's variants use the path's own
planes in the queue. The trace's own variant uses a ring of 65,536 slots (8 MB) in the same buffer, binding 60, and
takes a slot with its first record. With `radiance_cache_per_frame` every path of the sparse pass trains, so the
ring is 262,144 slots (32 MB) there. NVIDIA's SHaRC trains in an
update pass of its own over 4% of the pixels (its integration guide); ours trains inside the drawn paths, so the state
is moved instead of the paths.

The buffer is coherent with a barrier after each record: a reorder may move the thread to another core, whose cache does
not hold what it wrote (HLSL proposal 0027).

| meadow's flags | instr | preVGPR | spilled VGPRs | scratch B | stack B |
|---|---|---|---|---|---|
| records in registers | 28k | 247 | 0.5k | 33536 | 496 |
| records in memory | 26k | 193 | 0.2k | 17920 | 384 |
| everything compiled in, registers | 301k | 413 | 18.4k | 73984 | 1008 |
| everything compiled in, memory | 206k | 265 | 5.0k | 35584 | 688 |

Images: the same nine materials scenes, byte-identical. The closest hit (214-223) is the largest program now.

## Lamps and glowing surfaces, out of the hit shader

With the raygen at 193 the closest hit is the largest program (207 on the meadow's flags). One block cut at a time:

| cut | instr | preVGPR | spilled VGPRs | scratch B |
|---|---|---|---|---|
| nothing | 27.8k | 207 | 1.5k | 19968 |
| positional lights | 21.9k | 197 | 1.0k | 17408 |
| sampling emissive surfaces | - | 206 | 1.4k | - |
| the sky's sample | 23.7k | 196 | 1.1k | 17152 |
| all direct lights | - | 178 | 0.6k | 12288 |
| positional + emissive | 20.5k | 181 | 0.8k | 13312 |

RT_FLAG_SCENE_NO_LOCAL_LIGHTS (bit 12) folds the last row away: choosing among omni, spot and area lights through the
light grid, their visibility memory and reuse, and the sample of the emissive surfaces' pool. As built it is 17.9k
instructions, 181 preVGPR, 0.4k spilled, 13312 B of scratch and 576 B of stack (672 before). With water and terrain
compiled in (the valley's flags) the closest hit goes from 207 to 181 and from 33.3k to 21.8k instructions; there the
raygen stays the larger one (265).

Set while, for five minutes, no omni, spot or area light has reached the view (as gather_lights() takes them: within
range of the view and not faded out), no emissive surface was in the last built frame, and no material has turned
Emission on (RenderRaytracing::_has_local_lights()). A light is known before the frame picks its variant, so the first
frame it lights is already traced with it. update_scene_ubo() leaves positional lights and the emissive section out of the buffers
while the traced variant has no code for them, so the weights always match the code. Ray-traced GI keeps the code in, as
for gas and water. On CPU devices, which hold no second variant ready, a light that arrives builds one.

The variants that run beside the trace stand by with it: the transparents' light grid and indirect reuse's passes. Without
them a lamp, water or gas that came back left transparents with the raster lights until the grid's variant was built.

One case differs: a glowing material loaded more than five minutes before anything wears it. In the one frame it is
first drawn its light is found by bounce rays alone, as with emissive_lights off (0.6% darker in the test's one frame).

The bit was glaze's. Glaze now shares snow's bit (11): both are winter's, and no other bit of the variant key is free.

## Check

- Offline RADV: the numbers above, from the engine source with the new gates (bits clear = identical).
- Lavapipe: shadow_rays with and without rendering/pathtracing/scene_feature_elision, image identical; the
  mist bench keeps the volume variant. 24 Dec, materials bench clearcoat, transmission,
  water, caustics, subsurface, hair, mirrors, backlight and textures (custom shaders): byte-identical to the build
  without it, water with an empty shader cache too.
- Local lights (materials bench, 160x90, brightness of each of 81 frames against the build without the bit): an omni
  light and a glowing sphere that arrive, leave and return with the elided variant traced in between, by day and at
  night (no directional light): equal in every frame, and eight saved frames of each run byte-identical. Mirrors and clear
  coat stills byte-identical, with bounces and without.
- 4090: the trace pass time on the meadow and forest shots, elision on vs off, in one launch.
