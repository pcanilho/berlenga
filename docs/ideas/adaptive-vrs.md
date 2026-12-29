# Content-adaptive variable rate shading (raster)

Goal: cut the raster colour pass's fragment cost (the ground shader is the top raster cost on the meadow, 82 ms on the
reference PC) without any visible loss, by shading flat, low-contrast parts of the frame at 2x1, 1x2, 2x2 or coarser,
and keeping every pixel that carries visible detail at full rate.

## What shipped titles and talks do (newest first)

- **COD Modern Warfare 4, "Variable Rate Ray Tracing" (Olejnik, SIGGRAPH 2026 Advances).** Rays per pixel from
  disocclusion, temporal gradients and the previous frame's TAA "VRS mask". Raster VRS is still the input mask; the
  talk moves the same idea to ray budgets. Takeaway for us: the raster rate image is a by-product the PT side can
  reuse later (not in this change).
- **DOOM: The Dark Ages, "Variable Rate Compute Shaders" (id Software + Xbox ATG, GDC 2026, Microsoft write-up Apr
  2026).** Hardware VRS paid off on DOOM Eternal's forward passes; the visibility buffer moved shading to compute, so
  they emulate VRS in compute (about 1 to 2 ms at 60 Hz, heavy deferred passes about 30% cheaper). Our raster path is
  still forward clustered (the visibility buffer is phase 1 only, docs/ideas/visibility-buffer.md), so hardware VRS
  on the colour pass is the matching tool now; VRCS is the follow-up if phase 2 ever lands.
- **World of Warcraft: The War Within, VALAR (Intel + Blizzard, Dec 2024).** Rate mask from the previous frame's
  final colour with the NVIDIA estimator below (environment luminance 0.05, quarter-rate factor 2.13), thresholds
  0.25 to 0.33 "standard". **Alpha-tested draws (shaders with discard) are forced to 1x1 with the combiners**: under
  coarse shading a discard drops the whole coarse pixel and the coarse derivatives pick blurrier mips, which gave
  black edge pixels on foliage. 1.09x to 1.20x frame speedups.
- **Unreal Engine 5 Contrast Adaptive Shading (r.VRS.ContrastAdaptiveShading, 5.1 to 5.5).** "Variable Rate Shading
  based on the luminance from the previous frame's post process output"; edge threshold 0.2, conservative 0.1.
- **Gears 5 / Gears Tactics tier 2 (Microsoft, 2020-2021).** Sobel on the luminance of the final colour at the end of
  post-processing, used next frame; base pass, lighting, SSR, translucency; shadow passes excluded (the image is the
  camera's). 8 to 14% at 4K on PC; "Quality" preset "no perceptible impact".
- **Call of Duty: Modern Warfare (Drobot, SIGGRAPH 2020 Advances).** Software VRS in a forward+ renderer at "a
  resolution matching image frequency"; background for why the estimator must follow image frequency, not geometry.
- **NVIDIA Adaptive Shading (Yang et al., "Visually Lossless Content and Motion Adaptive Shading in Games", I3D/PACMCGIT
  2019).** The principled estimator the others build on, validated by a user study as visually lossless:
  - luma of the previous frame's final image in linear RGB, I = 0.299 R + 0.587 G + 0.114 B;
  - error of half-rate shading along x (and y separately): E = sqrt(1/(N-1) sum ((I_i - I_(i-1)) / 2)^2) per tile;
  - quarter rate error approximated by k E with k = 2.13 (1/f image spectrum fit);
  - Weber-law just-noticeable difference tau = t (I_avg + l), t = 0.15 and l = 0.05 at 76 pixels per degree
    (27" 4K at 25"), lower PPD needs a lower t;
  - full rate if E >= tau, quarter if k E < tau, half otherwise, x and y independent, no 4x4 by default;
  - previous image reprojected to the current frame (motion vectors, or depth + camera matrices for camera motion
    only); disocclusions forced to full rate; neighbouring tiles at most one rate step apart;
  - only opaque, non alpha-tested forward passes; 16x16 tiles; 0.2 to 0.3 ms at 4K on an RTX 2080; 5 to 20% of the
    frame, 20 to 60% of the VRS passes.
- **Riftbreaker (AMD FidelityFX VRS, 2022).** Luminance variance cutoff per resolution range (0.025 / 0.035 / 0.040);
  bloom must not take VRS (square artefacts). Background only.

No 2025-2026 source replaces the NVIDIA estimator for forward raster passes; the newest titles (WoW 2024, UE 5.x)
still ship it or a cruder edge test.

## What the fork does (built)

Viewport.VRS_ADAPTIVE (RenderingServer.VIEWPORT_VRS_ADAPTIVE), on the main viewport through `rendering/vrs/mode` =
Adaptive. Off by default until stills from a card that draws coarse pixels match. Forward+ and Mobile (what differs
there: "Phones").

1. **Analyse** (end of frame N, right after tonemapping, before 2D): a compute pass reads the tonemapped image at the
   centre of every internal (render resolution) pixel, so with DLSS the error is measured as displayed at the
   internal pixels' stride. Per VRS tile (the device's attachment texel, 16x16 on NVIDIA): E_x, E_y and I_avg of
   linear luma (NVIDIA estimator above) into a small RGBA16F tile image.
2. **Rate** (frame N+1, after the depth prepass, before the opaque pass): per tile, five depth samples (centre and
   four inset corners) are reprojected into frame N with the camera matrices (the reprojection the motion vector
   debug view uses); the worst ratio E / tau among them decides x and y, quarter only where k E < tau, never 4x4,
   and one step at most coarser than the four neighbours. A sample off the previous screen, or no analysis in frame
   N (first frame, resize, HDR output, MSAA 2D, XR), keeps the tile at 1x1.
3. **Exclusions per draw** (WoW 2024, NVIDIA 2019): every pipeline whose shader can discard (alpha scissor, alpha
   hash, alpha to coverage, any DISCARD), except a camera cut-out discard compiled out for that draw
   (CAMERA_CUTOUT_REACH false), takes fragment size 1x1 with combiner KEEP, KEEP, so the attachment never coarsens
   it. Shadow, depth, sky-bake and probe passes have no rate attachment.

Settings (read every frame): `rendering/vrs/adaptive_sensitivity` t, default **0.025** (see "A landscape's ground" and "Cloud check" below:
NVIDIA's user-study 0.15, for 76 PPD, and even 0.10 soften leaf litter at a 100% crop here). 0 turns adaptive shading
off at run time (all tiles 1x1, the A/B switch). `rendering/vrs/adaptive_environment_luminance`
l, default 0.05 (NVIDIA, WoW). Restart setting `rendering/vrs/mode` (0 = upstream, no rate attachment at all).

Debug: BERLENGA_VRS_STATS=1 prints, every 120 frames, the share of tiles at each rate (CPU readback of the rate
image, debug only).

Discards added on main later (15 Dec merge): the dithered visibility-range fade (sc_dither_fade) discards per pixel
in the colour pass as well, so a coarse discard would drop pixels the depth prepass kept (holes); those pipelines are
1x1. The MultiMesh record crossfade (GPU-driven plants, step 4) skips its colour-pass discard after the prepass
(color_after_prepass), so grass and plant crossfades keep VRS. Screen-reading surfaces (water, glass) are peeled per
pixel against the front layer's depth and refract the screen copy per pixel: 1x1.

22 Dec merge: the visibility buffer resolve (one draw per material that keeps its own pixels and builds 2x2 quads
per pixel for derivatives) and the software raster's visibility id emit are created at 1x1 as well.

Dynamic resolution (23 Dec): the buffers and the rate image keep the internal size and a frame draws only the render
size's part of them, at the origin. Both passes work on that part: the analysis steps over the output at the rendered
pixels' stride and the render size it measured is kept with its tiles, so the next frame, at another size, looks each
sample up in that grid. Tiles past the part stay 1x1 and are not counted in VRS_STATS. When a feature holds the frame
at the internal size after the first rate image was written, the rates are written again. Checked on lavapipe with the
two shaders alone: at 0.75 and 0.6 scale the rates equal those of buffers of that size, and across a size change they
equal an independent port except where a sample falls exactly on a tile edge. Before, about a quarter of the drawn tiles
had another tile's rate and 11 to 15% were coarser than their content allows.

Review (23 Dec): shaders that write DEPTH are 1x1 too, because the prepass, which has no rate image, wrote it per pixel.
On Direct3D 12 the rate is command list state, not the pipeline's: the driver sets the image's combiner to pass-through
when a full-rate pipeline is bound (Vulkan has it in the pipeline). The full-rate rule holds in the Texture and XR modes
as well, unlike upstream: a coarse discard makes holes there just the same.

**Coarse tiles that stayed coarse** (24 Dec). The analysed image was itself shaded at last frame's rates. A coarse tile's
inner differences are zero and its mips a level or two blurrier, so detail that needs full rate reads as smooth and the tile
stays coarse for good. Drawn on WARP, sand whose error is 1.28 times the threshold read 0.11 times it. NVIDIA's paper
(section on stability) and Stappen's thesis (TU Wien, 2019, 4.1) know the loop from the other side, tiles that flip between
two rates, and steady it with two thresholds or by keeping the finer of the last two rates. Neither brings lost detail back,
and Intel's VALAR and the Gears articles don't discuss it. So:

- The rate pass writes down the error each tile was judged by, carried along with the camera like the rates. While a tile is
  coarse its own picture can only raise that error, never lower it. What the picture shows counts 1/sqrt(w) in a fragment
  w pixels wide, since an even ramp shows that much too steep there: without it a ramp just under the threshold would flip.
- One coarse tile in 16, each of a 4x4 block in its turn, shades at full rate for a frame and is measured afresh. Where the
  analysed picture is accumulated (TAA, DLSS, FSR 2) a turn lasts 8 frames and the measurement is its last frame's. New
  detail in a coarse tile is seen after 16 frames at most (128 accumulated), and it costs 1/16 of what coarse rates save.
- Under a moving camera a tile is judged by the worst of its samples, as before, but carries on the error at one point only.
  Carrying the worst made errors spread a tile a frame: in a model of the tiles, quarter-rate tiles fell from 53% to none.
  Always the centre is no answer either: below half a tile a frame it never leaves its tile, and the errors stand still
  while the picture moves. So the point is another one every frame, the same in all tiles (stochastic filtering, Pharr et
  al. 2024; R2 sequence, Roberts 2018). The model, noise moving at 0.3 / 1.3 tiles a frame:

  | carried | quarter rate | coarser than its true error asks |
  | --- | --- | --- |
  | measured (ideal) | 53 / 54% | 0 / 0% |
  | the worst | 0 / 0% | 0 / 0% |
  | the centre | 44 / 37% | 3.2 / 2.9% |
  | the moving point | 51 / 51% | 1.8 / 1.9% |

  The passes themselves over 56 frames of a scrolling picture, coarse pixels averaged (lavapipe, 1280x720, 16 px tiles;
  measured alone each frame would have 66% quarter tiles):

  | pixels a frame | Forward+, worst / moving point | Mobile, worst / moving point |
  | --- | --- | --- |
  | 0 | 53 / 53% | 53 / 53% |
  | 1 | 53 / 53% | 0 / 41% |
  | 5 | 6 / 55% | 0 / 49% |
  | 21 | 14 / 55% | 1 / 47% |

  Tiles coarser than their own full-rate picture asks: 1.8% at most, and 3.7% at 1 pixel a frame on Forward+ (3.6% before).

Counting only the pairs that straddle two coarse pixels was looked at (24 Dec review) and left out. Inside a 2x2 block
half the pairs are zero, so the error reads 1/sqrt(2) of the difference two pixels apart. In an image with the 1/f
spectrum that the quarter rate's factor is fitted to, that is the difference one pixel apart: no bias. White noise reads
0.71 of its true error, an even ramp 1.41. Straddling pairs alone would read a natural image 1.41 too high, so a tile just
under the threshold would switch back and forth.

## Cloud check (8 Dec, lavapipe)

Lavapipe (Mesa 25/26) does not expose VK_KHR_fragment_shading_rate, so the cloud cannot draw coarse pixels. The two
compute passes were run as they are on real frames through RenderingDevice (/tmp test harness: analyse, then rate
without reprojection): their rate image matches a NumPy port of the estimator on 99.9% of tiles. Coarse shading was
then simulated by averaging each coarse pixel's full-rate pixels; this is pessimistic at geometry edges and thin
blades (real VRS keeps per-pixel coverage there, so a thin stem keeps its colour), and fair for texture detail inside
a surface, which is what VRS really loses. Plants bench, bracken patch on beech litter, 960x540:

| t | tiles coarser than 1x1 | worst 256 px tile PSNR (simulated) |
|---|---|---|
| 0.10 | 53% | 35.2 dB (litter visibly softened at 100%) |
| 0.06 | 42% | 40.0 dB |
| 0.04 | 30% | 45.6 dB |
| 0.025 | 24% | 50.7 dB |

0.04 was the default until 24 Dec: the first value that passes perf_gate's 45 dB worst-tile bar on the pessimistic simulation. The
estimator's weakness shows here: E is an RMS over the 16x16 tile, so a few leaves on flat ground average down to a
low error. The PC A/B times 0.04, 0.06 and 0.10 and compares crops, so the default can move up if the real coarse
shading keeps the litter at 0.06 or 0.10.

## A landscape's ground, DLSS, pages and leaves (24 Dec)

- **The ground was never coarse.** Its shader discards for a side page's bake (IN_BAKE_PASS) besides the camera cut-out,
  and the test for "only the cut-out discards" knew one form of guard only, so every ground pipeline was 1x1: the valley
  would have gained nothing. `discards_only_raster_passes()`, which the path tracer uses for the same question, now
  decides: a discard no colour pass can run keeps coarse rates. A unit test holds the ground's own shader to it.
- **Ground pages.** The split's pick draw (depth only, discards the pixels without a page) stays 1x1, so each pixel is
  sorted as before. The page shader and the blend take the tile's rate, with coverage and stencil per pixel. A coarse
  fragment's centre can fall on a pixel of the other kind: the page shader then takes its second try (the nearest page
  that holds the point, coarser or from above), the blend reads the page. Two pixels wide at most, and only where the
  tile is below the threshold. The ground's footprint comes from the camera, not from derivatives, so its texture level
  does not change with the rate.
- **DLSS.** The rates are measured on DLSS's output, so its jittered detail counts. Below the output size a coarse pixel
  shades one place where DLSS expects one per rendered pixel. Intel, who documented the same estimator with XeSS, found
  flicker and corruption at quarter rates and offers a 2x2-only mode: with any temporal upscaler at work the rates now
  stop at 2x2 (native resolution keeps 2x4 and 4x2). NVIDIA's DLSS guide says nothing on shading rates.
- **Thin leaves.** Plants whose shaders discard (burnt foliage, impostors, the far sward) are 1x1. Grass blades and
  leaves without a discard take the tile's rate: their outline stays per pixel, but a coarse centre can lie outside the
  blade, where its colour is extrapolated. Only tiles under the threshold are affected. Lavapipe has no coarse rates, so
  a 4090 still pair decides this one.
- **How much there is to win.** The estimator and the pessimistic simulation on two 4090 stills (1920x1080 to
  2560x1440), 2x2 at most:

| still | t | fragments left | worst 256 px tile (simulated) |
|---|---|---|---|
| valley, usual view | 0.025 | 92% | 49 dB |
| | 0.04 | 76% | 42 dB |
| | 0.06 | 53% | 38 dB (blocks visible at 100%) |
| meadow, storm | 0.025 | 44% | 48 dB |
| | 0.04 | 41% | 41 dB (leaves against the sky; real coverage stays per pixel) |

  Bare rock is detail nearly everywhere, so a valley has little to give at an invisible setting; the dark meadow and
  its sky have much, though its colour pass is not its large cost. The default moved from 0.04 to 0.025, the first value
  above 45 dB in both.

## Gate (no visual loss)

Eye check also for thin geometry in coarse tiles (grass blades, stems): a coarse pixel's shading sample sits at the
coarse pixel's centre, which can lie outside a thin triangle, so its attributes are extrapolated (Microsoft's VRS spec,
"center" interpolation); a blade that changes colour or flickers there would be a loss.

Raster frame with adaptive on and off in one launch (--fixed-fps 30, the grass shaders read TIME), 100% crops of
ground, grass edges, plant silhouettes and sky; tools/perf_gate.py image PSNR per tile plus eye check. Off must stay
byte-identical to the fork before this change when `rendering/vrs/mode` = 0.

## Phones (23 Dec): the Mobile renderer

What the newest sources say:

- **Arm GPU Best Practices 7.11 (issue 3.4, 2025).** Attachment rates suit "luminance variance, depth discontinuities,
  motion vectors"; 8x8 tiles are the ones to start with; rates over 2x2 "do not always give the substantial improvement
  required to justify the quality loss" up to Immortalis-G720; without reprojection, "limiting the shading rate to 2x2"
  is the cure for artefacts; reprojecting the whole previous image is overhead. The rate image can't be framebuffer
  compressed, so writing it from compute loses nothing.
- **Arm's attachment study (Vulkanised 2023; 8x8 tiles, at most 2x2).** 12 to 15% fewer GPU cycles, 3% more bandwidth.
- **Apple.** Metal's rasterization rate maps take one rate per row and one per column, not per tile, and the result
  has to be resampled: they serve foveation, and can't follow what a picture holds.

Which phones have the attachment (gpuinfo.org, Android, 23 Dec; reports with it of all reports of that GPU). Everything
else shades at full rate, as before.

| Yes | No |
|---|---|
| Adreno 710 to 850 (47/47, 132/135 of 730, 94/114 of 740, 77/85 of 750, 83/84 of 830, 50/52 of 840) | Adreno 610 to 660 |
| Mali-G615, G715, G720, G925, G1-Ultra, G2-Ultra | Mali-G52, G57, G68, G610, G710 |
| Xclipse 530 to 960 (2x2 at most) | PowerVR B and C series |
| PowerVR D series, Maleoon 910 to 935 | every Apple GPU (Metal) |

What Mobile does differently from Forward+:

- **No depth before the colour pass.** With SSAO there is a prepass, and its depth is used as on Forward+. Otherwise:
  - A camera that only turned: the analysis turns with it as if every point were far, which is exact.
  - A camera that moved: last frame's tiles are carried forward by last frame's own depth. Five points of each tile go into
    the four tiles around where they land, the finest rate winning, and a tile where nothing landed shades at full rate. It is
    the scatter with an atomic maximum of FSR 2 and 3's "Reconstruct previous depth", which carries depth between frames
    the same way.
  - That depth has to leave the tile memory: one full-size write a frame (at most 8 MB at 1080p, less compressed), which the
    saved shading has to pay back; no phone has measured it. So a small pass keeps five depths a tile only in frames where
    the camera moved (the render graph stores a depth buffer when something in the frame reads it). The first frame of a move
    has none and shades at full rate. With MSAA the colour pass resolves the depth; where the device can't, a moving camera
    shades at full rate.
  - The rate is 2x2 at most in both cases (Arm, above).
- Measured with the shaders on six camera moves at 30 frames a second (1280x720, posts 1.1 to 9 m away, 8x8 tiles): the
  share of tiles coarser than their own new content allows. The first version took the finest rate of the 3x3 tiles
  around, which covers 8 pixels of parallax, less than a walk past a near post.

| move a frame | 3x3 tiles around | carried forward | this frame's true depth |
|---|---|---|---|
| 17 cm sideways | 2.8% | 0.2% | 1.2% |
| 17 cm forward | 2.0% | 0.0% | 0.7% |
| 22 cm and a turn | 2.6% | 0.2% | 0.7% |
| 3 cm sideways | 0.3% | 0.0% | 0.3% |
| 17 cm back | 1.4% | 0.1% | 0.7% |

  Pixels shaded: 52 to 53% carried forward, 53 to 57% with the tiles around, 44 to 45% if the new picture were known.
- **8x8 tiles on Arm**, 16x16 elsewhere, within what the device takes.
- **Qualcomm.** The Vulkan driver took the density map there and dropped the attachment. The density map is read per bin,
  not per tile, so in Adaptive mode and outside OpenXR it now takes the attachment, where the device has one.
- **1x1 always**: alpha clip, discard, DEPTH writers, MultiMesh records fading by their own distance, and the tonemap
  subpass, which shares the colour pass's framebuffer and so its rate image: tonemapping one pixel in four would lose the
  edges that coarse shading keeps.
- **Screen readers follow the image** (24 Dec): water and glass, their discards included. Forward+ keeps them at 1x1 because
  it peels them, testing every pixel against the front layer's depth. Mobile draws them once, after all the opaque
  surfaces and with no depth of their own drawn before, so a coarse discard leaves no hole. Gears 5 runs its screen-space
  reflections and its translucency under the rate image too (Microsoft, "Moving Gears to Tier 2 Variable Rate Shading",
  2021); World of Warcraft keeps 1x1 for alpha-tested foliage only, whose edges went black (Intel, 2024).
- **`shade_once` surfaces** (29 Dec), the open sea: their outline is a shader's, so it is cut pixel by pixel with the sample
  mask ([shade-once.md](shade-once.md)).
- **The camera cut-out** (24 Dec). Mobile compiled its discard into every draw, so the ground, rocks and trees that carry
  it stayed at 1x1, and a tiler tested their depth late. It now tests each draw's reach as Forward+ does
  (`CameraCutoutReach`, shared) and drops the discard where the cut can't open. Several views keep it.
- **Dynamic resolution** no longer holds at the full size for a rate image: it covers the part drawn.

Pixels shaded on Mobile stills (1600x900, docs/bench/mobile_parity, 8x8 tiles, still camera), by the estimator alone: what is
always 1x1 (above) is not taken off, so a scene with much of it saves less.

| scene | 1x1 | 2x1, 1x2 | 2x2 | pixels shaded | worst 128 pixel tile against full rate, simulated |
|---|---|---|---|---|---|
| hair | 3% | 1% | 96% | 27% | 43.4 dB |
| impostors | 1% | 2% | 97% | 27% | 40.8 dB |
| snow | 4% | 5% | 91% | 29% | 40.0 dB |
| terrain | 6% | 1% | 93% | 30% | 38.9 dB |
| waterfalls | 1% | 19% | 80% | 30% | 41.6 dB |
| vegetation field | 5% | 11% | 84% | 32% | 42.3 dB |
| plants | 24% | 3% | 73% | 44% | 42.6 dB |
| rain | 25% | 4% | 71% | 45% | 41.8 dB |
| grass | 57% | 8% | 35% | 70% | 41.1 dB |

**Two real scenes at the default settings** (24 Dec, 1560x720, 8x8 tiles, 2x2 at most, Mobile). The passes ran in the engine
itself on a software driver without shading rates, on pictures shaded at full rate; the surfaces that keep 1x1 were drawn
black in a second run and taken off. Seen from a ship on the sea with the camera moving, and in a dense meadow with it still.

| scene | coarse pixels, water at 1x1 | water by the image | fragments a pixel | worst 128 pixel block |
|---|---|---|---|---|
| ship, along the quay | 37% | 55% | 0.75, now 0.64 | 43.4 dB |
| ship, open side | 40% | 55% | 0.72, now 0.63 | 42.4 dB |
| ship, at the gate | 40% | 54% | 0.73, now 0.65 | |
| ship, far side | 37% | 49% | 0.76, now 0.69 | |
| meadow, among the plants | 37% | the same | 0.73 | 43.0 dB |
| meadow, from above | 34% | the same | 0.75 | 50.5 dB |

- The sea is a third to two fifths of the ship's picture and its costliest material; about 40% of it now shades coarsely.
- The meadow's share is its sky, a plain colour. Of the plants and the ground 12% is coarse among them and 3% from above:
  leaves a few pixels wide need every pixel. Expect nothing there.
- The blocks compare the picture with coarse fragments averaged. With one of the four pixels taken instead, as a surface that
  marches through the screen may look, the worst is 39.5 to 40.4 dB on the ship and 40.1 dB in the meadow.

**The setting was read too late** (24 Dec). The Vulkan driver chooses between the attachment and the density map while the device
is made, and `rendering/vrs/mode` was defined after it. A project that set only `mode.mobile` got the density map on an
Adreno, and Adaptive did nothing. Both are defined before the device now, and the shader baker reads the target's value.
`mode.mobile` is Adaptive by default; a project that sets `mode` alone keeps that on phones (a headset's XR mode).

`RenderingServer.get_perf_feature_counters()` has `rate_tiles`, `rate_tiles_coarse` and `rate_shaded_percent`: 0 where the device
has no rates. They count tiles, not the surfaces in them that keep 1x1.

**Mali-G68 (Galaxy A35): nothing to gain.** Its driver lists no VK_KHR_fragment_shading_rate (Vulkan 1.3.219, read on the phone).
It lists VK_EXT_fragment_density_map with 32x32 texels, but Arm's own sample warns that "some devices report fragment density
map support only for the trivial density (1,1)" (Khronos Vulkan Samples, fragment_density_map, 2025), and Arm announced
variable rate shading with the generation after, Mali-G615 and G715 (2022). No phone has confirmed the first here. Adaptive
makes no images and runs no passes on it, so it costs nothing either. What lowers shading there is dynamic resolution.

**The density map and the images it may be used with** (28 Dec, #1210). `VRS_TEXTURE` crashed the same phone in the first pass
that had a density map, in vkCmdEndRenderPass. The phone reports `fragmentDensityMap` and `fragmentDensityMapDynamic`, but not
`fragmentDensityMapNonSubsampledImages`: every other attachment of such a pass has to be a subsampled image
(VUID-VkFramebufferCreateInfo-renderPass-02553), and only a headset's passes use those. The engine never asked. Subsampled images
may only be read with samplers made for them (nearest, clamped, fixed in the set's layout), so upscaling, glow, water and glass
could not read the frame. The driver now leaves such a density map unused outside OpenXR, and takes the shading rate attachment
where there is one. With OpenXR a pass that draws into ordinary images leaves the map out. docs/bench/vrs_modes changes the mode
while frames are drawn.

docs/bench/mobile_vrs shows what each pixel was really shaded at (the derivative of FRAGCOORD in a coarse fragment is its
size) and fails if a surface of the 1x1 list was coarse. .github/workflows/vrs-warp.yml runs it on WARP, Microsoft's
software Direct3D 12 device, the only one without a GPU that shades coarsely, and compares its stills with full rate ones.
It draws without a depth test (`--no-depth-test`): WARP stops in every draw that has one under a rate image (#822). First right
run, 24 Dec, 960x540 at the default sensitivity, on against off:

| | pixels shaded | 128 pixel block, worst | worst allowed by the content |
|---|---|---|---|
| Mobile, still / turning | 47 / 46% | 39.6 / 40.5 dB | 37.8 / 39.4 dB |
| Forward+, still / turning | 41 / 42% | 39.4 / 40.6 dB | 38.1 / 39.7 dB |

No tile of the still pictures was coarser than its own full-rate picture asks, and no 1x1 surface was coarse. "Allowed" is the
full-rate picture averaged over the fragments its own detail asks for: what the sensitivity costs when every rate is right.
tools/vrs_compare.py fails 2 dB under it, which the build where coarse tiles stayed coarse did (down to 29.7 dB). It is under the
45 dB of a change that must not show: the sand is softer in a 400% crop. By the same average 0.01 would hold 45 dB on this scene
and shade 59%. The graphics card's stills decide the sensitivity.

Whether a phone gets faster is for a phone to say.

## Other passes: path traced frame, motion, shadows, fog (8 Dec)

Checked where else coarse shading could cut cost:

- Path traced frame. The trace replaces the opaque and motion vector passes (render_forward_clustered_pt.cpp), the
  sun and lights use ray queries instead of shadow maps (`shadows_from_ray_queries`), and the volumetric fog is a
  compute pass over froxels. What is left on the raster side is the sky setup and the transparent layer. In the
  7 Dec 4090 canopy profile (pc-results/restir_7dec) all of it is about 0.2 ms of a 34 ms frame (trace 23.6 ms,
  ReSTIR reuse 7.4 ms, DLSS 2.2 ms, fog 0.11 ms). Nothing for VRS to win there; PT frames stay at 1x1.
- Motion pass (raster frames with upscaling). It draws into the colour pass framebuffer, which carries the VRS
  attachment, so the adaptive rate already covers it. Coverage, depth and the choice of surface stay per pixel at a
  coarse rate; only the interpolated motion vector inside one surface is taken at the coarse fragment centre, an
  error well under a pixel on the calm tiles that get coarse rates. The PC crop gate (TAA/DLSS on) covers it. The
  pass's cost is still to be split into vertex and fragment work (next-batch-motion-diag.md): if it is vertex
  bound, no shading rate helps it.
- Shadow passes. Depth only: no fragment shader runs except for discard materials, which are forced to 1x1 anyway.
  The shading rate cannot reduce rasterisation or depth testing, so VRS gives nothing. The shadow cost levers are
  caching and LOD (shadow caching thread, shadow-only blade LODs).
- Volumetric fog and other full screen compute. Already decoupled from the pixel grid (froxels). Variable rate
  compute (DOOM TDA) only pays for full screen compute shading, which this fork does not have until a visibility
  buffer resolve exists.
- The path traced counterpart is Variable Rate Ray Tracing (Olejnik, SIGGRAPH 2026 Advances, COD MW4):
  undersampling stable tiles with temporal reconstruction, supersampling disocclusions, a ray budget load balancer
  and temporal gradients (Schied A-SVGF) to detect change. It is built around the engine's own temporal denoiser.
  Here DLSS RR is the denoiser and its guide documents no sparse or variable ray input, so skipped pixels would
  reach RR as holes; the parts that fit are per pixel path continuation (PT bounce cost owner) and reservoir reuse
  in stable areas (ReSTIR owner), not a raster change.

## Not built (follow-ups)

- Motion adaptation (NVIDIA eq. 17-22, display persistence blur): needs per-object velocity, not only the camera's;
  wind-swayed plants would be judged blurrier than they are.
- Per fine pixel coverage under coarse shading for alpha-tested materials (gl_SampleMask with VRS, D3D12 tier 2 /
  Vulkan fragmentShadingRateWithShaderSampleMask): no shipped title documents it; the plants here have no alpha test.
- Variable rate compute (DOOM TDA) for full-screen compute passes, if the visibility buffer phase 2 lands.

## Sources

- https://advances.realtimerendering.com/s2026/ (Olejnik, Variable Rate Ray Tracing in COD MW4)
- https://developer.microsoft.com/games/articles/2026/04/variable-rate-compute-shaders-doom-the-dark-ages/
- https://www.intel.com/content/www/us/en/developer/articles/technical/velocity-luminance-adaptive-rasterization.html
- https://www.intel.com/content/www/us/en/developer/articles/technical/xess-velocity-and-luminance-adaptive-rasterization.html
- https://indxzero.github.io/ue544cvarwiki/articles/r.vrs.contrastadaptiveshading.edgethreshold
- https://devblogs.microsoft.com/directx/gears-vrs-tier2/
- https://research.activision.com/publications/2020-09/software-based-variable-rate-shading-in-call-of-duty--modern-war
- http://leiy.cc/publications/nas/nas-pacmcgit.pdf
- https://gpuopen.com/learn/integrating-vrs-in-the-riftbreaker/
- https://learn.microsoft.com/en-us/windows/win32/direct3d12/vrs
