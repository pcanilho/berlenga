# Temporal upscaling on the Mobile renderer

`Viewport.scaling_3d_mode` on Mobile takes two temporal upscalers: Snapdragon GSR 2 (`SCALING_3D_MODE_GSR2`, any
Vulkan or Metal device) and MetalFX (`SCALING_3D_MODE_METALFX_TEMPORAL`, where the device has it). A spatial upscaler
sees one frame, so fine geometry crawls as the camera moves; a temporal one adds up the samples of several jittered
frames.

## What others ship (checked December 2026)

| Technique | Fit for the Mobile renderer |
| --- | --- |
| [MetalFX temporal](https://developer.apple.com/videos/play/wwdc2025/211) (Apple) | Taken on Apple devices. The scaler takes an input that is a part of its texture, which dynamic resolution needs. |
| [Snapdragon GSR 2](https://github.com/SnapdragonGameStudios/snapdragon-gsr) (Qualcomm, BSD-3-Clause) | Taken elsewhere, the two-pass fragment version: Qualcomm recommends it for phones, 0.9 to 1.1 ms to 1260x2800 on a Snapdragon 8 Gen 3 against 1.8 to 2.4 for the compute versions. Runs on any vendor's GPU. *Neverness to Everness* ships it ([GDC 2026 recap](https://www.qualcomm.com/developer/blog/2026/05/snapdragon-game-studios-developer-forum-gdc-2026-recap)). |
| [Arm ASR](https://github.com/arm/accuracy-super-resolution-generic-library) (from FSR 2.2.2) | Compute, more passes. A later choice for Mali if GSR 2 costs more there than expected. |
| FSR 2 | Compute, sized for desktop cards; Forward+ keeps it. On Mobile the mode becomes GSR 2. |
| Arm Neural Super Sampling, [Adreno Neural Fusion](https://www.qualcomm.com/developer/blog/2026/09/introducing-adreno-neural-fusion-sdk-for-snapdragon-mobile-platforms) | Need the newest GPUs (Snapdragon 8 Elite Gen 6 and up for the second). Same inputs as here, so they can join later. |
| Unity STP | Compute. Its motion vector order is the one used here: the camera's from depth, movers drawn over it. |
| Mob-FGSR (SIGGRAPH 2024) | Frame generation with super resolution, about 1.7 ms on a Snapdragon 8 Gen 3. Research code. |

## How a frame goes

1. The projection is jittered and textures get the mip bias, as in Forward+.
2. The opaque and transparent passes run unchanged. Their depth is stored, as a later pass reads it.
3. **Motion Vectors**: of the opaque list, only what moves by itself is drawn again, into an RG16F target cleared to -1
   and tested against the finished depth. That is: a transform set this frame, vertices skinned or blended this frame,
   particles, a MultiMesh written since the last frame, and materials whose vertices or cut-outs follow `TIME` or whose
   `vertex()` reads `PREVIOUS_FRAME`. Skipped when nothing does.
4. **GSR 2 Convert**: the camera's motion from the depth where the target still says -1, the nearest depth of a 3x3 block
   for silhouettes, and the edge term. For MetalFX the same shader writes the plain motion (**Camera Motion**).
5. **GSR 2 Upscale** or **MetalFX Temporal**, before depth of field, glow and tonemapping, which then run at the output size.

Two changes to Qualcomm's second pass, each measured below:

- **History through a Catmull-Rom filter** in five bilinear taps (Jimenez, "Filmic SMAA", SIGGRAPH 2016) where the picture
  moves. The original's single bilinear tap softens a moving picture a little every frame.
- **Velocity rejection** (as in Unity's HDRP). What a mover uncovers holds the mover in its history, and the clamp to the
  colours around lets part of it through where the background has detail, for eight frames and more. The first pass now
  writes how far each pixel moved by itself, and where that differs from the last frame's, the mean of the colours around
  takes the history's place. Without the camera's part, so a jerky camera loses nothing. Costs one fetch, and a second
  motion texture once something has moved.

The last output is the history: the two textures change places every frame. Only depth of field, which draws over the
picture, needs a copy.

With the mode off, none of these passes exist and no shader or pipeline of theirs is compiled.

Not covered, as in Forward+: transparent surfaces have no motion of their own (they take that of what is behind them).
A headset keeps to its own reprojection and gets bilinear scaling.

## Motion from a shader uniform

The motion pass runs `vertex()` twice, for last frame and for this one, and both calls read this frame's uniforms. So a
uniform that moves vertices (a share between two simulation steps, a clock that can pause) is taken for no motion, and
leaves a trail. The material says where it was, as with Unreal's `PreviousFrameSwitch`:

```glsl
uniform float share; // Set every frame.
uniform float share_before; // The value `share` had last frame.
void vertex() {
	VERTEX += INSTANCE_CUSTOM.xyz * (PREVIOUS_FRAME ? share_before : share);
}
```

`PREVIOUS_FRAME` is true in the call for last frame only. A material whose `vertex()` reads it, itself or in a function it
calls, counts as moving on Mobile and Forward+. Its transform, bones and MultiMesh records are last frame's by themselves.
Set `share_before` every frame, also once `share` stands still. On Mobile the built-in was always false before, and on Forward+ reading it
made nothing count as moving. The path tracer has motion vectors of its own and doesn't read it.

`docs/bench/mobile_upscaling --steps=uniform` against `--steps=written`: 24 balls written 15 times
a second and blended between, against the same places written every frame. Pixels of 960x540 off by more than 40 of 255,
12 frames in a row, with a new step in every fourth (lavapipe, 28 December 2026):

| | before | now |
| --- | --- | --- |
| Mobile, GSR 2, still camera | 1,032 to 3,740 | 0 or 1 |
| Mobile, GSR 2, panning camera | 878 to 2,624 | 0 |
| Forward+, FSR 2, still camera | 2,974 to 4,024 | 0 to 2 |
| Forward+, FSR 2, panning camera | 2,355 to 3,432 | 0 |

MetalFX takes the same motion texture and was not run.

## Where a mode is not available

- MetalFX temporal without support for it: MetalFX spatial where there is that, else GSR 2.
- MetalFX temporal at a scale outside the device's limits: GSR 2.
- FSR 2 on Mobile: GSR 2. GSR 2 on Forward+: FSR 2.

## Dynamic resolution

Both work with `rendering/scaling_3d/dynamic_resolution`: a frame draws a part of the buffers, and the upscaler is told its
size. The history is at the output size, so nothing is lost when the part changes. MetalFX is held to the scaler's own limits.

## Seeing that it runs

`RenderingServer.get_perf_feature_counters()`: `temporal_upscales` counts upscaled frames since the start, `object_motion_draws` of
`object_motion_listed` is how many of the opaque draws were drawn again for their motion. The passes have GPU timestamps
of their own (the names in bold above).

## Measured (28 December 2026, lavapipe, `docs/bench/mobile_upscaling`, 960x540, 60% per axis)

Against the same frames at twice the size with 4x MSAA, by `tools/upscaling_compare.py`: psnr in dB (higher is closer), crawl
is how much the error of a 4x4 block changes between frames (lower is steadier), and the share of pixels far off.

| | still camera, movers | panning camera | walking camera |
| --- | --- | --- | --- |
| Full size, no upscaling | 28.1 / 0.18 / 2.1% | 28.2 / 1.45 / 2.0% | 28.2 / 1.30 / 2.0% |
| FSR 1 | 24.3 / 0.29 / 4.6% | 24.5 / 3.07 / 4.4% | 24.2 / 2.85 / 4.6% |
| GSR 2 as Qualcomm has it | | 26.0 / 2.74 / 3.1% | 25.6 / 2.00 / 3.3% |
| with the history filter | 27.2 / 0.59 / 2.7% | 26.8 / 2.44 / 2.7% | 26.4 / 1.74 / 2.8% |
| with velocity rejection too (shipped) | 27.6 / 0.55 / 2.3% | 26.8 / 2.43 / 2.6% | 26.5 / 1.73 / 2.7% |

- With a still camera a spatial upscaler shows the same wrong picture every frame, so its crawl is only the movers'. GSR 2's is
  the jitter on wires thinner than a pixel.
- Controls: the jitter's y turned round gives 24.6 dB for a still view in place of 27.6; movers left out of the motion pass
  smear, 26.1 dB in place of 27.2 at that step.
- Dynamic resolution at 80% of a 75% buffer gives 26.8 / 2.42 / 2.6%, what 60% alone gives.
- 5 of 20 opaque draws are redrawn for their motion: the two boxes, the skinned tube, the MultiMesh and the swaying leaves. The
  fences, wires and floor are not. A MultiMesh of 3000 culled on the GPU (`--crowd`) works the same.
- With the mode off or FSR 1, 16 pictures with glow, glass and depth of field are byte for byte those of the engine before.

Cost, counted by Arm's offline compiler (2026.7), not measured on a phone:

| Longest path, cycles a pixel | Mali-G68 | Mali-G720 |
| --- | --- | --- |
| Convert, a pixel of the input | 1.3, with movers 2.1 | 1.0, with movers 1.1 |
| Upscale, a pixel of the output | 8.9 (6.0 without the two changes) | 3.9 (3.0) |

At 1080x2340 from 60% that is about 6.4 ms on a Galaxy A35 (3.8 billion cycles a second, the rate that matched its SSAO). It has
to be won back by the 64% of pixels not shaded, which a scene that is limited by its vertices or the CPU does not do.

`docs/bench/mobile_upscaling/times.gd` measures modes inside another app and returns the times as text: the whole frame, then
the motion vectors and the upscaler apart.

### GSR 2 on an iPhone 17 Pro Max (28 December 2026, `times.gd` in a release app, 2868x1320 from 60%)

| GPU ms | first run | second run, warm |
| --- | --- | --- |
| Whole frame, full size | 1.20 | 2.60 |
| Whole frame, GSR 2 | 3.54 | 4.54 |
| Motion Vectors | 0.32 | 0.30 |
| GSR 2 Convert | 0.29 | 0.38 |
| GSR 2 Upscale | 2.18 | 2.88 |

- The still view goes from 27.1 dB (27.2 in the second run) on the third frame to 29.2, where full size has 28.9 and 29.2 and
  bilinear 26.6 and 26.7. So the jitter and the history are right on Apple's GPU.
- The upscaling costs 2.8 to 3.6 ms, and this scene is too cheap for the pixels it saves to pay that back. A scene at full
  size needs roughly 5 ms of work by the pixel to come out even. `--heavy` in `main.gd` is such a scene, and `times.gd` now
  runs both.
- MetalFX was asked for and GSR 2 ran: **the exported app did not link MetalFX**, so the engine found none of its classes and
  took the phone for one without it. metal-cpp looks its classes up by name, so nothing in the library asks the linker for
  the framework. The Xcode project names it now, as a weak link: iOS 14 and 15 don't have it.
- MetalFX encodes its passes itself, out of reach of the driver's timestamps. While timestamps are taken, a copy of one pixel
  of its output follows, and the time that ends is MetalFX's.
- With `GODOT_MTL_FORCE_BARRIERS=1` (off by default) the scaler itself waits for nothing before it reads: it takes a fence,
  which the driver doesn't give it.

### MetalFX on the same phone (29 December 2026, engine 841fbf9286, warm)

The harbour demo from its berth, 540 lines to 2868x1320, each upscaler twice, there and back:

| GPU ms | whole frame | its own passes | fps |
| --- | --- | --- | --- |
| GSR 1 | 10.72 | 0.57 | 68.8 |
| MetalFX spatial | 10.77 | 1.21 | 64.5 |
| GSR 2 | 12.12 | 1.96 (motion 0.04, convert 0.12, upscale 1.80) | 56.1 |
| MetalFX temporal | 16.99 | 3.32 (motion 0.03, camera motion 0.03, MetalFX 3.26) | 53.3 |

The bench scene, 2868x1320 from 60%: 1.99 ms at full size, 5.48 with MetalFX temporal (motion 0.20, camera motion 0.08,
MetalFX 4.84). Its still view starts at 28.9 dB and settles at 31.8, where full size has 28.9, bilinear 26.6, and GSR 2 had
29.2 the day before.

- MetalFX temporal has the best still picture measured and costs the most: 3.3 of the 8.3 ms of a frame at 120 Hz. GSR 1 stays
  the one to take for 120 Hz; MetalFX temporal is for a game that aims at 60.
- MetalFX spatial takes twice GSR 1's time for its pass and gives the same whole frame.
- Unexplained: with MetalFX temporal, about 3.5 ms of the harbour's frame lie outside the upscaler's passes and the tonemapping, more than
  with any of the other three. It is not the callback and its barrier, which MetalFX spatial has too, nor the stored depth and
  the motion pass, which GSR 2 has too. A guess: a frame's GPU time runs from its first pass to its last, and the first passes
  run beside the last frame's MetalFX, so that time counts in both frames. The harbour's `upscaler_check.gd` now gives that
  overlap, and every step outside the upscaler that differs.
- Two things may have made these times too long, and neither is measured yet. Apple's temporal scaler starts with a slower
  version and compiles the fast one in the background, unless
  [`requiresSynchronousInitialization`](https://developer.apple.com/documentation/metalfx/mtlfxtemporalscalerdescriptor/requiressynchronousinitialization)
  is set; it was measured about a second after it was chosen. And a held frame rate leaves the GPU idle, iOS lowers its clock,
  and the same work takes more ms. `upscaler_check.gd` and `times.gd` now show frames as soon as they are done and give MetalFX
  ten seconds first; `upscaler_check.gd` lists its pass second by second, so the change of version shows. The bench's light
  scene leaves the GPU idle at 120 fps too: its ms are an upper bound.
- The engine leaves the property off: the picture is the same meanwhile, and a game would stand still while it compiles.

### GSR 2 was black on Android phones (29 December 2026, fixed)

On a Galaxy S25 (Adreno 830) and A35 (Mali-G68) GSR 2 ran without an error, and its still view had 4.6 dB. A black picture
has 4.60. The upscale shader is `precision mediump float`, and so was the dither it includes: these GPUs calculate that in 16
bits, whose largest number is 65504. The noise takes the dot product of the pixel's place with (171, 231), which is past that
from a few hundred pixels on; the fraction of infinity is NaN, and NaN is written as black. The iPhone run had a right picture,
and lavapipe calculates `mediump` in 32 bits. The dither is highp now, whatever shader includes it.

To run `mediump` as 16 bits without a phone: pass the fragment shaders' SPIR-V through `spirv-opt --convert-relaxed-to-half`
between glslang and the driver, on lavapipe. 960x540, dB against twice the size:

| GSR 2 | 32 bits | 16 bits, before | 16 bits, now |
| --- | --- | --- | --- |
| still view, settled | 29.0 | 5.0, right only in the top left corner | 30.0 |

With the fix, `times.gd` in 16 bits gives 28.5 early, 30.1 settled and 26.6 panning, against 26.9, 29.2 and 26.7 in 32 bits.
`times.gd` says WRONG PICTURE now, and saves the pictures with `save_to`.

Both phones draw it right with the fix (30 December 2026, dB against twice the size):

| | early | settled | panning |
| --- | --- | --- | --- |
| A35, GSR 2 | 27.1 | 29.2 | 26.6 |
| S25, GSR 2 | 27.2 | 29.2 | 26.6 |
| both, full size | 29.4 | 29.4 | 27.0 to 27.2 |
| both, FSR 1 | 25.2 to 25.3 | 25.2 to 25.3 | 24.7 to 24.8 |
| both, GSR 1 | 24.9 | 24.9 | 24.5 |

GPU ms and fps, 2340x1080 from 60%, the light scene and the heavy one (`times.gd`, `heavy`), once there and back:

| | full size | FSR 1 | GSR 1 | GSR 2 | GSR 2's passes: motion, convert, upscale |
| --- | --- | --- | --- | --- | --- |
| A35, heavy | 40.2, 22 fps | 29.7, 27 fps | 25.9, 30 fps | 26.5, 30 fps | 0.43, 0.92, 7.72 |
| A35, light | 18.1, 35 fps | 18.6, 36 fps | 16.0, 40 fps | 19.9, 40 fps | 0.68, 1.40, 13.10 |
| S25, heavy | 6.9, 119 fps | 6.3, 120 fps | 6.1, 120 fps | 6.1, 120 fps | 0.13, 0.28, 1.30 |
| S25, light | 4.7, 120 fps | 5.2, 120 fps | 3.8, 120 fps | 4.5, 120 fps | 0.24, 0.50, 2.28 |

- On the A35 GSR 2 pays in a scene that is limited by its pixels, a third off the frame, and costs as much as GSR 1 there for 4 dB
  more in a still view and 2 in a pan. In the light scene it takes longer than full size there.
- The same passes take 1.5 to 1.8 times as long in the light scene on both phones, on the same number of pixels. A lower GPU
  clock would do that; it was not read. So the rows compare within a scene only, and the S25's, held at 120 fps, hardly at all.

Open: MetalFX's cost with its fast version, and those 3.5 ms, on an iPhone (the harbour's upscaler check).
