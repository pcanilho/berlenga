# Path tracer closest hit: registers and spills

The base closest hit (every opaque material's hit group) is the path tracer's largest program. An audit
counted 216k instructions and 15k spilled registers. Occupancy limits trace throughput on large GPUs, so the
goal here is fewer live registers and spills with the same image.

## Sources

- NVIDIA, "Path Tracing Optimizations in Indiana Jones: Shader Execution Reordering and Live State Reductions"
  (L. Bavoil, May 2025). It removed spilled live state at the trace call by turning a loop into branches, demoting
  values to fp16, using 16-bit counters and packing. Spilled bytes fell from 222 to 84 and TraceMain from 3.63 to
  3.08 ms. Their tool is Nsight Graphics' per-call-site live state view.
- Laine, Karras, Aila, "Megakernels Considered Harmful: Wavefront Path Tracing on GPUs" (HPG 2013). A
  megakernel's register use is set by its largest inlined path, which drags occupancy for every path.
- The earlier note in `optimisation.md`, "Path tracer pipeline build memory: one call site". Drivers inline every
  call, so code size is the sum over call sites of each callee's size. The remedy is one call site per heavy
  function. That note cut the integrator's copies; this one applies the same rule inside the material evaluation.

## How it is measured

`tools/rt_shader_stats` (added with the inline shadow rays work) compiles the pipeline's stages on RADV's null device (navi31) and reads the compiler
statistics: instructions, spilled VGPRs and SGPRs, scratch and pre-scheduling VGPRs (the real register demand;
RADV caps ray tracing stages at 132 VGPRs, so anything above spills).

The figure depends on the specialization constants. With every constant at its default (all scene features
compiled in, the per-group light path) the base closest hit is about 205k instructions; that is the audit's
figure. Default constants also mean zero bounces, which compiles the per-group light path used only without
bounces; frames with bounces use the one-light path. A real scene elides the features it does not use (`RT_FLAGS` bits 11 to 17), so a forest scene with no
hair, snow, ground, mud or wet surfaces (flags `0x1003f900`) compiles to about 71k. Both are tracked below.

Image check: the lavapipe materials bench (hair, hair cards, hair back light, coat, back light, transmission;
320x180, 4 spp, 24 frames, cache and reordering off). Two runs of one build are bit-identical on all six, so any
pixel that moves is a real change.

## Cut 1: one call per lobe density and per hair evaluation

Each heavy function was called more than once from the same caller, so the compiled code held several copies:

- Hair shells evaluate the fibre twice (the light direction and its mirror). `hair_f()` and `hair_pdf()` now take
  both directions and share the outgoing-side terms (azimuthal offsets, attenuation per lobe, tilt), adding the two
  sums at the end in the same order as before.
- `evalCombinedBRDFSeparate()` called the specular term in two branches (with and without a separate specular
  normal). One call now takes the prepared data from either branch.
- `surface_continuation_pdf()` and its helpers called the same inner density in several branches. Each is now
  called once and the result reused.

| Base closest hit, RADV navi31 | Instructions | Spilled VGPRs | Pre-sched VGPRs |
|---|---|---|---|
| Forest flags `0x1003f900`, main | 70594 | 3499 | 202 |
| Forest flags, cut 1 | 66927 (-5%) | 3499 | 202 |
| All features `0x30000904`, main | 197722 | 11140 | 239 |
| All features, cut 1 | 167844 (-15%) | 10448 (-6%) | 239 |
| Hair scenes `0x3001f904`, main | 138371 | 5899 | 231 |
| Hair scenes, cut 1 | 109524 (-21%) | 5438 (-8%) | 219 |

Image: bit-identical to main on all six materials bench scenes.

Tried and dropped: evaluating the two hair directions in a loop (more spills), and folding the ground relief's
four taps into a loop (-0.6%).

## What is left

Stubbing parts out (3 bounces, all features elided, 66.8k / 3680 spills) shows where the rest is:

- The BSDF evaluation for light samples is about 44% of the spills: `evalCombinedBRDFSeparate()` still has three
  copies (sun sample, lamp sample, emissive sample). The sun and lamp samples are mutually exclusive per hit, so
  one call site serves both (cut 2, below).
- The emissive triangle sample alone: without it 47k instructions and 1.9k spills.
- Ground and mud blocks: about 30k instructions each when the scene has them.

## Cut 3: the vehicle mud's four taps in one loop

`vmud_at()` takes the mud's gradient by finite differences: the field at the point and at three neighbours, each
through four calls of `vmud_all()`, `vmud_streaked()`, `vmud_height()` and `vmud_crack()`, so sixteen copies of
the mud noise. Each is now one call in a four-step loop over the same points, as the water surface's normal and
foam gradient (above, in `optimisation.md`). The early outs and the order of arithmetic are kept.

| Base closest hit on PR 463 (RADV) | Instructions | Spilled VGPRs |
|---|---|---|
| All features, before / after | 116000 / 98238 (-15%) | 8149 / 6543 (-20%) |
| Mud on, other features elided (`0x3003b904`) | 62296 / 44814 (-28%) | 4332 / 2782 (-36%) |

Image: a scratch scene with a wet and a dry mud-coated box (cracks on the dry one) is bit-identical to main.
The materials bench is unaffected (no mud).

## What did not pay

- Emissive triangle sample: stubbing its emitter lookup (`material_emission()` on the light's material) removes 29%
  of the forest spills, but that is the emitter's own texture and UV work, needed for the image. Reordering it after
  the BSDF raised spills, one UV path for both channels saved 0.2%, and its BSDF copy is only 1 to 2.5%. Sharing a
  light list with the sun and lamps (one sample from analytic lights and emissive triangles together, as RTXDI's
  polymorphic lights) would remove it, but changes the sampling and so the image; not done here.
- Ground: no heavy function is called from several places any more. The scan projections in a loop and stubbing the
  repeated helpers (dune tone, ripple sort tint, crack height) changed nothing; the ground's cost is many distinct
  small functions.
- A loop around the triplanar texture sample: no change.

## Cut 2: one light and BSDF evaluation for sun and lamp samples

Stacked on the inline shadow rays work (#457), which edits the same functions. `lights_evaluate_light()` replaces
the positional and directional evaluations; each kind keeps its own steps before and after the BSDF. The one-light
path calls it once. The per-group path (no bounces) keeps two calls: a two-step loop around one call cut spills
(9115 to 6607) but grew scratch (34k to 49k bytes) and pre-scheduling VGPRs (262 to 320).

| Base closest hit on #457 | Instructions | Spilled VGPRs |
|---|---|---|
| Forest, #457 / cut 2 | 40725 / 39466 (-3%) | 2636 / 2557 |
| All features, #457 / cut 2 | 121143 / 116000 (-4%) | 8771 / 8149 (-7%) |
| Hair, #457 / cut 2 | 64199 / 59364 (-8%) | 4178 / 3683 (-12%) |

Image: bit-identical to #457 on all six materials bench scenes.

## Cut 4: a sharp surface's specular motion in raygen (24 Dec 2026)

Ray Reconstruction takes the motion of what a sharp surface reflects (`nvidia-pt-dev-nov.md`). Finding it takes a ray
query with the alpha test and the hit triangle's previous pose, and every closest hit carried that code, though only
the camera's hit on a surface below 0.25 roughness runs it: leaves, grass and ground never do. NVIDIA's advice behind
the choice of place: a query object holds state for the whole traversal, and values kept across a trace are live state
to be kept small ([RTX best practices](https://developer.nvidia.com/blog/best-practices-using-nvidia-rtx-ray-tracing/)).

The hit now writes what the lookup needs into the pixel's own guide images (the surface's motion, its curvature) and
sets a flag; `dlss_rr_finish_specular_motion()` in raygen does the lookup.

Where raygen does it decides the outcome, because a pipeline runs at its largest program's registers. Right after the
camera's trace, inside the path loop, the whole path's state is live across the query. After the last sample almost
nothing is. The mirror replacement walk moved there too.

| RADV, base material, Ray Reconstruction on | Instructions | VGPRs | Scratch (bytes) | Memory reads |
|---|---|---|---|---|
| Closest hit, before / after | 37947 / 33626 (-11%) | 216 / 204 | 22016 / 18944 | 4356 / 3283 (-25%) |
| Raygen, before | 28709 | 192 | 17408 | 1696 |
| Raygen, lookup right after the trace | 33655 | 253 | 37632 | |
| Raygen, lookup after the samples | 34090 | 201 | 19712 | 2022 |
| Grass blade's closest hit, before / after | 33482 / 29414 (-12%) | 225 / 213 | 24832 / 21760 | 6127 / 5347 (-13%) |
| Same, bounces | 27664 / 25398 (-8%) | 225 / 213 | 24576 / 21504 | 4872 / 4336 (-11%) |

Guides compared on lavapipe with flat, curved and moving mirrors, a wet floor, glass and a moving camera, for each
`path_core`: albedos, normals and roughness bit-identical, motion within 0.001 pixels (it is rebuilt from the camera
ray), final picture bit-identical. Not timed on hardware yet.

On batch 6, with the flags of two real scenes (RADV compiles the traversal and every hit group into raygen at each trace,
so raygen's own code is measured without hit groups):

| Instructions / VGPRs / memory reads | Before | After |
|---|---|---|
| Valley (`0x2007f18a`), closest hit | 48999 / 225 / 6784 | 44104 / 213 / 5338 |
| Valley, raygen's own code | 23051 / 150 / 669 | 24982 / 153 / 770 |
| Valley, raygen with the hit groups in it | 191122 / 238 / 13020 | 212226 / 248 / 14310 |
| Bamboo meadow (`0x2067f102`), closest hit | 42196 / 220 / 5252 | 37385 / 208 / 3933 |
| Bamboo meadow, raygen's own code | 9326 / 130 / 264 | 11057 / 133 / 363 |
| Bamboo meadow, raygen with the hit groups in it | 30012 / 188 / 1662 | 35532 / 195 / 1978 |

So where a driver compiles raygen like RADV, the valley's largest program grows by 10 registers; where it calls the hit
shaders, the largest one shrinks by 12. Only a run on the card tells which it is.

`rendering/pathtracing/reflection_motion_after_paths` (restart, off until it is timed on a real card) turns it on: off, the hit does the lookup itself, as on
batch 6. The environment variable `BERLENGA_PT_REFLECTION_MOTION_LATE=0/1` overrides it, and the log says at start-up
where the lookup runs. The replacement walk of
mirrors stays after the paths in both, so off is close to batch 6 but not equal: with the valley's flags the hit takes
49681 / 225 / 6866, raygen with the hit groups in it 186324 / 244 / 12441.

What the guides hold between the hit and raygen, on a pixel whose `DLSS_RR_SHARP_FLAG` is set (written by the camera ray's
hit, or by the first layer in front of it, in `dlss_rr_hand_over_specular_motion()`): the specular motion's xy and the
diffuse albedo's alpha are the surface's motion in trace space, the specular albedo's alpha is its curvature; on a metal the
velocity holds its largest curvature and the marker 4096. Raygen puts both alphas back to 1. Every other pixel's alphas are 1.

The parked values steer the result, so the guide images and the velocity are `coherent` and the hit ends its writes with
a barrier: a reorder may continue the path on another shader core. A faint premultiplied layer that takes the motion
over from a metal behind it writes its own velocity; left out, the marker (4096) reached the denoiser.

The payload's normal is set only when the hit samples the path's next ray, which a half-clear layer does in a random share
of the frames. So `shade_and_bounce()` writes the layer's own normal in the others too: without it, glass at 45 degrees
took the normal of what stood behind it, in over 400 pixels of a test scene, wrong by up to 1 pixel, other pixels each frame.

Known limit: hot air bends the camera's ray by millimetres (`rt_volume_bend()`), and raygen takes the unbent ray to the hit's
distance. A mirror behind a fire differs from the hit's own lookup only along the outlines it reflects: about 45 pixels of
480x270, by up to 1.7 pixels; everywhere else within 0.002. Following the bent ray again in raygen matches the hit but adds
24000 instructions with the valley's flags. Keeping the distance to the surface's plane instead takes 7 more registers
and changes nothing that can be seen.
