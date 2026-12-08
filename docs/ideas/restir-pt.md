# Real-time path tracing with ReSTIR PT Enhanced (plan, 4 Dec 2026)

Goal: path traced frames at 60 fps on an RTX 4090 with no loss of detail, at 1 sample per pixel at the DLSS internal
resolution, fed to DLSS Ray Reconstruction. This note owns the reuse (ReSTIR) half. The cost of each sample (opacity
micromaps, SER, Mega Geometry, the drop to 1 spp, DLSS scaling and frame generation) is the optimisation note's
(docs/ideas/optimisation.md).

Supersedes the verdict in restir-enhanced.md (2 Dec), which weighed a full ReSTIR PT against a 16 spp path tracer.
At 1 spp the question changes: reuse is what makes one sample look like many.

## The budget

Measured (grass bench, bamboo shot, 4090, 1080 x 1920): about 39 ms per sample at full resolution. At DLSS Performance
(a quarter of the pixels) about 10 ms a sample if the trace scales with pixels. ReSTIR PT Enhanced measures 13 to 15
ms for its whole frame at 1920 x 1080 on an RTX 5880 Ada (Table 1: initial sampling 6.5 ms, temporal 3 ms, spatial
3.6 ms); its reuse passes, at a quarter of the pixels, should cost 2 to 3 ms here. RR then runs at output resolution.
So 60 fps (16.7 ms) is reachable only together with the per-sample cuts.

## What the papers and engines do now

- **ReSTIR DI** (Bitterli et al., SIGGRAPH 2020), **ReSTIR GI** (Ouyang et al., HPG 2021), **GRIS / ReSTIR PT**
  (Lin et al., SIGGRAPH 2022): reservoirs of paths, temporal and spatial reuse through shift mappings (reconnection,
  random replay, hybrid).
- **ReSTIR PT Enhanced** (Lin, Kettunen and Wyman, I3D 2026, PACMCGIT 9(1) 13): 2 to 3x faster than ReSTIR PT and
  more robust. Reciprocal (paired) spatial reuse halves the shift cost (section 3); dual ray footprint reconnection
  test with c = 0.02 replaces tuned thresholds (section 4, eq. 5); duplication maps lower the temporal confidence cap
  where samples are copied, c_cap = lerp(20, 1, D^0.1) over a 17 x 17 window (section 5); direct and indirect light in
  one reservoir (6.1); branchless reservoir code, 64-byte reservoirs, compaction of replay pairs, forced reconnection
  at NEE light vertices, Russian roulette at initial sampling only (6.2); vector-valued resampling weights for colour
  noise (6.3); dual motion vectors at disocclusions (Zeng et al. 2021) (6.4).
- **NVIDIA RTXDI 3.0 / 3.1** (github.com/NVIDIA-RTX/RTXDI, ChangeLog): ships ReSTIR PT; 3.1 adds stagnancy-driven
  decorrelation at final shading and firefly handling so the signal suits DLSS-RR (which prefers temporally
  independent samples), and compatibility-guided neighbour selection (CGNS) for foliage. 1.2 added permutation
  sampling in temporal reuse.
- **ReSTIR PG** (Zeng, Kettunen, Wyman, Wu, Ramamoorthi, Yan and Lin, 2025): path guiding distributions fitted from
  the resampled paths themselves, used for the next frame's initial candidates; lower error and fewer correlation
  artifacts at 1 spp.
- **ReSTIR BDPT** (Hedstrom, Kettunen, Lin, Wyman and Li, 2025): bidirectional paths for caustics and hard-to-reach
  lights; about 50 ms a frame. Later, if caustics need it; our photon caustics cover water.
- Engines: Cyberpunk 2077 RT Overdrive and Alan Wake 2 use RTXDI ReSTIR DI with ReSTIR GI or SHaRC and DLSS-RR;
  Unreal MegaLights avoids reservoirs for direct light (docs/ideas/other-engines.md); RTX Remix uses ReSTIR GI.

## Build order

Each step lands behind a project setting, on by default only after a PC comparison at 100% crop shows no detail lost.

1. **The sky as a sampled light** (rendering/pathtracing/sky_light_sampling). Today the sky reaches a point only
   through bounce rays that escape, the main noise outdoors at 1 spp (under canopy, streets, windows). Environment
   next event estimation with MIS (power heuristic) against the bounce ray, from an equal-area octahedral importance
   map with hierarchical warping (Falcor EnvMapSampler; Clarberg 2008; Clarberg et al. 2005), rebuilt each frame from
   the radiance map. The visibility ray stops where a bounce ray would (glass, water, back-lit leaves block it), so
   the two strategies weigh the same light and the expectation is unchanged. A ReSTIR reservoir can then hold sky
   samples too.
2. **ReSTIR PT core** in separate passes after the main trace, replacing the in-trace light_reuse and indirect_reuse:
   the main trace writes each pixel's initial reservoir (one path from the unified direct + indirect path tree, its
   random seed, reconnection vertex and radiance there) and a compact primary surface record; a temporal pass, a
   paired spatial pass (3 neighbours, sigma 16 px) and final shading with vector weights. Reconnection shift first
   (covers rough first and second vertices: foliage, ground, walls), footprint test, duplication map cap, dual motion
   vectors.
3. **Hybrid shift with random replay** for glossy and wet first vertices, water and glass: per-bounce seeded random
   numbers and a replay mode in the hit shaders; replay pairs compacted.
4. **RR fit**: RTXDI 3.1's decorrelation and firefly handling, CGNS for foliage neighbours.
5. **ReSTIR PG**: guiding the initial candidates from the reused paths.

## Acceptance

PSNR and FLIP against 1024 spp references at 1 spp after 16 frames (lavapipe for correctness, the PC for time),
mean brightness unchanged at high spp (no bias), and 100% crops of foliage, soft shadow edges and thin geometry,
raster against path traced, before anything turns on by default.

## Step 1 results

Lavapipe, 480x270, `docs/media/showcase --shot=canopy` (pergola, leaves, glass under a procedural sky that is the
ambient light), 8-bit PSNR against 1024 spp with sky sampling off:

| spp | off | on |
|---|---|---|
| 1 | 21.86 dB | 23.01 dB |
| 4 | 27.72 dB | 29.01 dB |

Mean pixel value at 256 spp: 76.96 off, 77.01 on, reference 76.97, so no bias. The gain is in sky-lit shadow
penumbrae and the shaded faces under the slats; open ground, which the sun lights, does not change. GPU cost still
needs the PC A/B (one extra visibility ray per shading point while the sky is the ambient light).

Low bounce counts brighten slightly in shade: the sky is now also sampled at a path's last vertex, as lights always
were, where before it arrived only through a bounce ray the bounce limit no longer traced. That light belongs in the
image (in the canopy shot at 3 bounces the 256 spp means differ by under 0.1%); with indirect_reuse on, its own first-bounce MIS stays
slightly inconsistent with the sky sample until step 2 replaces it (review note on PR 439).

## Step 2b: radiance cache under environment fog

The radiance cache was off whenever environment fog was on, because the trainer recorded the bounce segment's fog
with the surface and a reader then fogged it a second time. The fork's bounce-segment fog is the analytic fog from
the camera to the hit point (`rt_env_fog_at()`), a function of the hit position, so the trainer now takes it back
out exactly: L_surface = (L_recorded - inscatter) / transmittance. Cells hold surface light alone, as in Jarosz,
Donner, Zwicker and Jensen, "Radiance Caching for Participating Media", ACM TOG 27(1), 2008, and NRC (Muller et
al., SIGGRAPH 2021), which cache surface radiance and leave the medium to the path. Surfaces fogged below 25%
transmittance do not train (the division would raise the half-float payload's rounding; their readers shade in
full), and fog-disabled materials neither read nor train while fog is on.

Lavapipe, 480x270, `--shot=room --fog=0.08`, 16 frames, PSNR against 128 spp with the cache off:

| spp | cache off (old fog behaviour) | cache on |
|---|---|---|
| 1 | 29.23 dB | 30.49 dB |
| 4 | 33.59 dB | 34.85 dB |

Means 124.61 (off, 4 spp), 124.69 (on), 124.88 (reference): no visible bias. The cache also ends bounce paths
early, so on the GPU it should cut time as it does without fog; PC A/B pending.

## Step 2, slice 1: reuse passes after the trace

indirect_reuse (ReSTIR GI) no longer resamples inside the trace. The trace writes each pixel's initial reservoir;
a temporal pass (last frame's reservoir for the surface) and a spatial pass (3 neighbours from this frame's temporal
reservoirs, 16 px) run as dispatches of the same pipeline, raygen branching on a pass index in the push constant,
then shade. Spatial reuse now sees this frame's samples rather than last frame's. Off by default, as before.

Lavapipe, 480x270, 16 frames, PSNR against 256 spp (room) or 1024 spp (canopy):

| Shot | off | in-trace (old) | passes (new) |
|---|---|---|---|
| room --gloss=0.25, 1 spp | 21.09 | 24.25 | 24.68 |
| room --gloss=0.25, 4 spp | 21.73 | 25.39 | 25.91 |
| room, enhanced, 1 spp | | 25.44 | 25.73 |
| canopy, 4 spp | 29.25 | 28.94 | 28.62 |

Indoors the passes gain 0.3 to 0.5 dB on the old version. Outdoors both lose to no reuse and darken the image
(canopy means 76.2 off, 75.4 old, 74.7 new): a blocked reconnection is dropped after resampling (RTXDI's visibility
bias correction), which loses light, and two passes drop twice. Slice 2 makes the shifts visibility-aware with
pairwise MIS (Bitterli 2022; ReSTIR PT section 6; Enhanced section 3, paired reuse to halve the rays): a neighbour's
sample counts here only if this surface sees it, and the canonical sample's weight against each neighbour uses
whether that neighbour sees it.

## Step 2, slice 2: visibility-aware pairwise MIS

Both passes now resample with pairwise MIS (Bitterli 2022, chapter 9; RTXDI's pairwise mode; ReSTIR PT): each
neighbour (or last frame's reservoir) is weighed against the canonical reservoir alone, M_i p_i / (M_i p_i + M_c p_c)
over k, and the canonical sample takes the rest of each pair. The reconnection's target includes visibility: a
neighbour's sample is traced to from here, the canonical sample from each neighbour's surface (2 rays a neighbour;
paired reuse will halve them). Nothing is dropped after resampling.

| Shot, 4 spp | off | slice 1 | slice 2 |
|---|---|---|---|
| canopy: PSNR / mean | 29.25 / 76.22 | 28.62 / 74.71 | 28.78 / 75.97 |
| room --gloss=0.25: PSNR / mean | 21.73 / 11.60 | 25.91 / 12.47 | 25.58 / 13.09 |

The outdoor darkening is mostly gone (mean 75.97 against 76.22 without reuse); the room's mean moves toward the
reference's (16.7 at 256 spp; 8-bit means of AgX-mapped noisy frames sit low). Outdoors reuse still loses about 0.5
dB to the path's own sample: under an open sky most of the diffuse lobe's light is sky the sky sample already finds,
and reconnection adds the neighbours' noise. Next: paired spatial reuse (Enhanced section 3), then the unified
direct + indirect reservoir so reuse covers what the sky and light samples carry.

## Step 2, slice 3: paired spatial reuse, and a bias found

Spatial reuse now follows ReSTIR PT Enhanced section 3: three pairing tables (254 x 254, built in
render_raytracing.cpp by the paper's tiled 2 x 2 shuffles; sigma = sqrt(8 / (9 pi)) R = 8.5 px, matching the
16 px disk used before; measured sigma 8.45, mean distance 10.65 px) give each pixel three partners whose offsets
point back, tiled with a per-frame offset and flips. A pair pass traces each pair's two shifts once (the pair's
first pixel writes both), then the spatial pass resamples. Shift rays per pixel: 3 instead of 6.

Writing it exposed a bias in slices 1 and 2 and in the old in-trace reuse: the canonical sample's MIS weight
against a neighbour counted the neighbour's target even when the sample could not be shifted there (a glossy x2,
which only rough points and the sky may reconnect to), so the weights of glossy-x2 samples summed below one and
their light was lost, while other regions came out bright. In the room shot that light is the sun patch the
glossy floor throws on the back wall: at 64 spp the old reuse and slice 2 lose it entirely, the paired version
draws it as the reference does (fork/restir/indirect_reuse_bias_room.png). Both directions of a pair now use the
same shift rule; the temporal pass (same surface, last frame) lets any sample shift both ways.

64 spp, room --gloss=0.25, 8-bit mean (256 spp reference without reuse: 16.70; without reuse at 64 spp: 15.74):
old 15.55, slice 2 17.06, slice 3 15.82. PSNR at low spp drops (4 spp: 23.61 against slice 2's 25.58), because the
light that was missing is a noisy caustic-like patch; the earlier gains were partly that bias. Canopy, 4 spp: 28.83
dB, mean 75.99 (76.22 without reuse).

## Step 4 (early): decorrelation for DLSS Ray Reconstruction

RTXDI 3.1 (ChangeLog 3.1.0; its library's default parameters: factor 0.4, stagnancy exponent 0.5, EMA 0.2, age
over 40 frames) keeps ReSTIR's signal suited to RR, which expects samples independent from frame to frame. Each
reservoir now carries its sample's age (7 bits of the flags word) and a smoothed stagnancy (a new eleventh word,
reprojected by the temporal pass); with RR on, the spatial pass shades with the pixel's own initial sample with
probability saturate(1.6 sqrt(stagnancy)), and stores the resampled reservoir as history either way. Both
estimates are unbiased, so the mixture is. Forced on without RR on lavapipe: canopy mean 75.96 (75.99 without),
room 4 spp 13.18 (14.09; within that shot's noise). Its effect needs RR on the PC. RTXDI's firefly replacement
(boiling filter) is not in yet.

## Step 2, slice 4 (design): one reservoir for direct and indirect light

ReSTIR PT Enhanced section 6.1: the pixel's reservoir holds either the camera hit's light sample (NEE, reconnecting
at the light point) or its bounce (reconnecting at x2), resampled together, so reuse covers both and the light
reuse's separate in-trace pass (light_reuse) goes.

- The record at x1 grows to what evalCombinedBRDFSeparate() needs for plain surfaces (base colour, metalness,
  roughness, dielectric F0, energy compensation, back light, clearcoat and its alpha and normal, the light models;
  about 10 uints), and the weight becomes the throughput before x1's BSDF. The target becomes the full BSDF
  (diffuse and specular lobes) times the cosine and the geometry term, so glossy primaries reuse too. Hair,
  subsurface, anisotropic and transmissive x1 keep tracing without reuse.
- Initial candidates: the positional NEE sample (light point, area density = selection pdf x the light's own) and
  the first bounce of any lobe (density = surface_continuation_pdf()), combined by MIS as the trace does now; the
  sky sample of step 1 joins as a direction. Directional lights stay outside the reservoir (one shadow ray, no
  variance to reuse).
- The trace then leaves out, at the camera hit, the positional NEE and the first bounce's returned light; the passes
  add them back from the reservoir.

This changes the camera hit's shading in raytracing_closest_hit_common_inc.glsl, which the path tracing core owner
also edits; it lands after agreeing the change there.

## Step 2, slice 4a: every reflection lobe of the camera hit

The reuse no longer covers only the diffuse lobe. A camera hit that the record can describe exactly (no hair,
subsurface, anisotropy, coat, specular normal, transmission or back light; rougher than a mirror) records its
material (baseColor, metalness, roughness, F0, energy compensation, light models; record now 19 uints), the
throughput before its BSDF, and per sample the density of the bounce direction over all its lobes
(surface_continuation_pdf()). The targets and the final shading use the full BSDF (evalCombinedBRDFSeparate()),
so glossy floors and metals reuse too. The closest hit only calls hooks in the new
raytracing_restir_pt_inc.glsl (rt_pt_lobe_taken(), rt_pt_x1_pdf(), rt_pt_x1_record()), which fold away with
indirect_reuse off.

Checks (lavapipe, 480x270):
- Reuse off: byte-identical to b998297c (room and canopy, 2 spp, radiance cache off for repeatability).
- Reuse on, room --gloss=0.25 at 64 spp: mean 15.79 (no reuse 15.74, slice 3 15.82): no bias. 4 spp: 23.70 dB
  (slice 3: 23.61). Canopy 4 spp: 28.50 dB, mean 75.89.
- Raster against path traced with reuse on, 100% crop of the canopy shadows: no detail lost
  (fork/restir/canopy_raster_vs_pt_reuse_crop.png).

Not yet: the footprint test at x1 for glossy first hits (Enhanced eq. 5 at x1); x1 is taken as rough.

## Step 2, slice 4b: positional lights in the same reservoir

The camera hit's omni and spot light sample joins the reservoir beside its bounce (Enhanced section 6.1). Where the
record describes the surface (slice 4a's rules), the hit is not under water caustics and light_reuse is off, the hit
takes one directional and one positional light per sample (lights_evaluate_direct_lighting_per_group()) and keeps the
positional sample's light index, the two random numbers of its cone sample, its selection density, its shadow
transmittance and what it added (a capture in raytracing_lights_inc.glsl, rt_pt_capture, never read with reuse off).
Raygen takes that light back out of every sample shaded from the reservoir and makes it a candidate; the reuse passes
shade it from the reservoir with everything else. Directional lights, emissive meshes and the sky sample stay in the
trace.

- Sample and shift. A light sample is (light, u); it moves to another surface by replaying u there (random replay,
  Jacobian 1 in primary sample space; the random replay shift of Lin et al. 2022, GRIS). Its target
  is the luminance of the light's unshadowed contribution through the full BSDF; the transmittance from the surface
  that owns it rides in the reservoir, and a shift traces a new shadow ray (the pair pass for spatial partners).
- Candidates and weights. Per sample, one bounce and one light candidate. Positional lights are never hit by rays, so
  the two strategies cover disjoint sets of paths and each candidate's MIS weight is one over the samples (Talbot et
  al. 2005 multi-strategy RIS with disjoint supports).
- Lights are renumbered every frame (gather_lights() sorts by importance). The buffer gains last frame's index to this
  frame's (the same table light_reuse keeps), so last frame's reservoirs keep their lights; a light gone drops its
  sample.
- Surfaces that keep their lights in the trace (caustics, materials the record can't describe) give a shifted light
  sample a target of zero, so no light is counted twice.

Checks (lavapipe, 480x270, 16 frames):
- Reuse off: byte-identical to 76b7803a (room and canopy, 2 spp, radiance cache off).
- The night street (--shot=night --bulbs=0, a new option that leaves the point lights without their glowing bulbs):
  PSNR against 1024 spp without reuse, by samples per pixel:

  | spp | no reuse | slice 4a (lights in the trace) | slice 4b |
  |---|---|---|---|
  | 1 | 21.97 dB | 25.28 dB | 26.19 dB |
  | 2 | | 27.22 dB | 26.39 dB |
  | 4 | | 29.67 dB | 28.55 dB |

  Lit walls match the reference within 0.6% (block means); the shadowed ground reads about 1.5 levels dark at 64 spp in
  slice 4a and 4b alike, so that predates this slice (to look into with the jitter fix below in place).
- Raster against path traced at 1 spp with reuse, 100% crop of the lamp shadows: shapes and poles kept
  (fork/restir/night_raster_vs_pt_lights_reuse_crop.png).
- Room --gloss=0.25 at 64 spp with reuse: mean 15.79 (slice 4a 15.79): unchanged where there are no positional lights.

Found on the way: the lamp shots (lights, night) had their omni lights inside the lamp poles, so the path tracer's
shadow rays all stopped on the pole and the lamps lit nothing; the raster's shadow bias hid it. Moved beside or into
the bulb.

A first version evaluated the light sample with its own copy of the selection and the visibility memory's update
inside the hit shader; lavapipe crashed (signal 11 in the JIT code) once the visibility lists filled. Going through
the existing per-group evaluation with the capture avoids the second copy.

Jitter: without Ray Reconstruction the samples after the first spread over the pixel (anti-aliasing), so they hit
other points, even other surfaces, than the one the pixel's record describes. They now keep their own paths and only
the first sample feeds and is shaded from the reservoir (with RR every sample stays on the pixel centre and all take
part). Without that, 2 spp with reuse was worse than 1 spp. The rule lives in the closest hit (rt_pt_x1_here: the camera hit of sample 0, or of
every sample with RR), so a jittered sample neither arms the lobe, defers its light nor writes the record.

Not yet: the reservoir's light is one resampled sample, so at 2 to 4 spp without RR the trace's own light samples
still win by about 1 dB; at 1 spp (the target, with RR) the reservoir wins. A pixel could shade several reservoir
samples later.

## Footprint test at a glossy metal camera hit

Enhanced eq. 5 at x1: with slice 4a a metal x1 samples x2 through its GGX lobe, so the forward footprint takes the
lobe's peak density 1 / (4 pi alpha1^2) in place of the cosine lobe's (rt_ir_reconnectable()). Room with a polished
metal floor (--gloss=0.25 --metal=1, a new showcase option), enhanced reuse, 1 spp: 23.92 dB against 23.93 before
(neutral; no reuse 20.82); 64 spp mean 9.60 against 9.56 without reuse (no bias). Kept for the rule's sake.

## Step 3 (design): hybrid shift with random replay

Today a sample moves to another surface only by reconnection at x2, which the shift rule allows only where x2 is
rough (footprint test) or the sky. A glossy or wet x2 (a puddle, a lacquered floor, a window) is reused by its own
pixel alone, and those are the noisy places at 1 spp. The hybrid shift (Lin et al. 2022, GRIS; used by ReSTIR PT
and Enhanced) replays the sample's random numbers from the other surface for as long as the vertices are
not reconnectable, then reconnects at the first pair that is.

- Random numbers per bounce. Each bounce after x1 draws from its own stream, seeded from the path's seed and the bounce
  index (rng = hash(seed, k)), so a vertex that uses more or fewer numbers in the shifted path does not throw the rest
  out of step. With reuse off nothing changes (the streams are only reseeded when the reservoirs are on).
- Reservoir: the path's seed and k, the index of the reconnection vertex (the first rough x_k with a rough x_(k-1)
  or the sky), with x_k, its normal and the radiance from it as now. Two uints more.
- Replay. The pair pass (and the temporal pass) trace the shifted path from the other surface: the same per-bounce
  streams through the hit shaders in a replay mode (a payload flag: sample the BSDF as usual, but no light samples,
  cache reads, caustics or guide writes) up to x_(k-1), then reconnect to x_k. The Jacobian is the product over the
  replayed vertices of the ratio of the BSDF sampling densities, times the reconnection's geometry ratio at x_k (as
  GRIS derives it). A replay that ends early, changes lobe or misses x_k's visibility gives zero.
- Cost. A replay is a short path per pair, only where the sample is not reconnectable at x2; Enhanced compacts
  the pixels that need it into a list before tracing so the warps stay full. The replay length starts capped at 2
  bounces, to be tuned on the PC.

This needs a replay mode in the closest hit (raytracing_closest_hit_common_inc.glsl) and per-bounce streams in the
path loop, both the path tracing core owner's code; it lands after agreeing them there.

## Step 3a and 3b-1: streams and the replay pass

- 3a (raygen): past a reused camera hit each segment draws from pcg_hash(path seed ^ segment * phi), so a replay
  stays in step however many numbers a vertex takes. Night street 1 spp unchanged (26.15 dB).
- 3b-1: the camera hit's random number state before its lobe pick goes to the record (rt_pt_lobe_begin(), at the top
  of sample_surface_continuation()) and into the reservoir with its sample. The replay runs as its own dispatch,
  rt_launch_band.pass = RT_PASS_IR_REPLAY (4): the closest hit then samples its BSDF with the numbers raygen hands it
  through the payload, reports the density, and shades and writes nothing (a uniform branch). rt_ir_replay() in raygen
  retraces a pixel's camera ray and the replayed bounce. Self-test: replaying each pixel's own sample from its own
  surface landed on the same x2 for every pixel tested (room, 1 spp). Reuse off byte-identical.

## Step 3b-2: the hybrid shift

A sample whose x2 is not reconnectable (footprint test) can now move to other surfaces by replaying x1's lobe and
reconnecting at x3 (Lin et al. 2022, GRIS; ReSTIR PT). The rules, with the reasons:

- Kind. A sample is hybrid when x2 is not reconnectable from x1, x2 is rough (RT_IR_MIN_ROUGHNESS) with a BSDF the
  reuse evaluates exactly (no coat, hair, subsurface, anisotropy or transmission), its path goes on (bounce limits) and
  does not end in the radiance cache, and the edge x2 to x3 passes the footprint test with x3 rough (or the sky). Both
  ends of the reconnecting edge must be rough: a glossy lobe evaluated at a direction it did not sample is all noise.
  The same test runs on the shifted path at the receiving surface; a shift landing on a path of another kind fails, so
  the shift stays a bijection between the kinds.
- Domain. x1's lobe numbers (primary sample space) times the area at x3 (solid angle for the sky). Random replay keeps
  the numbers and reconnection keeps x3, so the Jacobian is one. The contribution is
  F = f1 / p1 * V G(x2, x3) * (E2 p2 + f2 L3): E2 is x2's own light (emission and light samples, replayed with the
  path's stream for that segment), p2 the density of x2's bounce (all lobes), f2 x2's BSDF times the cosine, L3 the
  light from x3. A trace's candidate was drawn with density p2 G, so its weight is lum(F) / (p2 G). The trace keeps
  such paths past x2 without Russian roulette, so p2 G is the whole density (Russian roulette there would leave the
  ended paths' E2 outside the domain).
- Replay. The reuse passes trace replays, so any pass after the trace puts the hit shaders in replay mode (uniform
  branch on rt_launch_band.pass, no payload bit): the camera hit samples its BSDF only; x2 runs
  shade_local_surface() at its one call site with the segment's stream, without the radiance cache, caustics, guides,
  record writes or the light visibility memory's atomics, then rt_pt_x2_eval() returns x2's BSDF and density towards
  x3. The payload keeps next_ray_dir as an octahedral unit vector, so raygen hands over x3 as a direction from the
  ray's origin plus its distance in hit_t, and the hit returns x2's roughness as the x of a unit vector.
- Storage. Reservoir 16 uints (hybrid bit, F as float rgb, the path's seed); record 35 (x2's density and BSDF from the
  trace). A shifted sample is stored with its F at the new surface; the pair pass stores F' over the sample's own
  target in the transmittance slot, so the spatial pass's code is unchanged.
- Temporal pass: last frame's hybrid sample is replayed from this pixel; this frame's sample at last frame's surface
  (same surface, seen now) is taken as the identity shift.
- Approximations: emission or sky at x3 keeps the MIS weight against x2's light sample that the trace gave it (the
  shifted x2 would weigh it slightly differently); transparent layers in front of a shifted x2 or x3 are not seen by
  the replay.

Tests (lavapipe, 480x270): reuse off byte-identical (room, canopy). Self-replay: every hybrid sample shifted to its own
pixel reproduced its contribution within 1% (89 of 89, metal room). The first version passed x3 through
next_ray_dir and lost it in the octahedral packing.

Results, Enhanced rules on (the hybrid kind needs the footprint test), 1 spp against the references:

| Shot | before | hybrid shift |
|---|---|---|
| Metal room (--gloss=0.25 --metal=1) | 23.34 dB | 23.35 dB |
| Night street (--bulbs=0) | 23.95 dB | 23.99 dB |

Metal room at 64 spp: mean 9.61 against 9.60 before (no bias), crops alike. The gain is small because the kind is rare
in these shots: on the night street 176 pixels hold a hybrid sample (60 are still left to their own pixel), against
71,000 light samples and 11,400 reconnectable bounces. The shift is there for glossy camera hits close to what they
reflect. A glossy x2 (a puddle seen from a wall) would need x2's lobe replayed as well (reconnection at x4), not done.

Found on the way: with the Enhanced rules on, the night street scores 23.95 dB at 1 spp, against 26.15 with them off
(same build family); the duplication cap trades noise for fewer copied blotches, which PSNR against a converged
reference counts against it. To weigh on the PC with Ray Reconstruction on, where blotches matter more than noise.

## Step 4: vector weights, dual motion vectors, and a history fix

Vector weights (Enhanced 6.3; RGB ReSTIR, GRIVAPP 2026): a pixel shades with the sum of m_i F(Y_i) W_i over every
sample its resampling saw, in colour, instead of F(Y) W_Y of the one sample kept. The kept sample still goes to the
reservoir (next frame's history); only the shading changes. The decorrelation step for Ray Reconstruction keeps its own
sample when it picks it. Reuse off stays byte-identical.

Dual motion vectors (Zeng et al. 2021; Enhanced 6.4): when the temporal surface test fails (a disocclusion), the
pixel looks at the occluder seen there last frame, takes that surface's own motion and tries the history there.
Enhanced rules only. On a panning night street (showcase --pan=0.08) the disocclusions are thin and the second look
rarely finds history; kept, it costs nothing when the first look succeeds.

The history fix: with a still camera, half of the room's surfaces failed the temporal test every frame. Their
previous position, read through the driver's world-to-object matrix and back, came out centimetres to metres off on
lavapipe (inverse(gl_ObjectToWorldEXT) round-trips exactly; gl_WorldToObjectEXT does not on some instances). A
still, undeformed, non-procedural instance now returns the hit itself as its previous position: exact on any driver
and one matrix product cheaper. Motion vectors for Ray Reconstruction use the same function. Reuse off stays
byte-identical.

Results, lavapipe 480x270, 16 frames, 1 spp against the references:

| Shot | step 3b-2 | vector weights | + history fix |
|---|---|---|---|
| Metal room, Enhanced on | 23.35 dB | 23.40 dB | 24.73 dB |
| Night street (--bulbs=0), Enhanced off | 25.83 dB | 25.87 dB | 28.12 dB |
| Night street, Enhanced on | 23.99 dB | 24.02 dB | 23.99 dB |
| Canopy, Enhanced off | 24.80 dB | 24.84 dB | 25.57 dB |
| Night pan, Enhanced on | | 23.46 dB | 23.54 dB |

Reuse off on the night street: 21.97 dB. Means sit closer to the references (night 82.36 against 83.23; vector
weights alone removed the slice 4b darkening at 64 spp). The Enhanced rules now cost 4 dB on the night street; the
duplication cap throws away the history that now survives. To weigh on the PC with Ray Reconstruction.

## Step 5: lean ReSTIR PG (rendering/pathtracing/indirect_reuse_guiding, off)

ReSTIR PG (Zeng et al., SIGGRAPH Asia 2025) fits path guiding distributions to the paths ReSTIR keeps after reuse:
those are distributed as the path contribution, so the directions they leave a vertex by follow incident light times
BSDF times cosine there (the paper's section 3.3), with no radiance weights needed. The paper guides every bounce with
four vMF lobes per cell and measured +55 to +95% frame time (11.4 to 17.7 ms, 16.9 to 32.8 ms, 13.2 to 21.9 ms at
1080p). Paulo picked a lean version, off by default, judged on the 4090 (5 Dec).

What is built:
- Cells: the radiance cache's cell rule (0.25 m near the camera, doubling every octave past 8 m, split by facing axis),
  32768 entries of 36 uints after the light remap in the reuse buffer (4.7 MB). No new binding or flag: bit 3 of the
  reuse parameter.
- Splat: the spatial pass splats the direction of the sample each pixel keeps (bounces only, not light samples or
  hybrids), unweighted, with its E-step responsibilities under the cell's current fit, into a fixed-point accumulator
  that alternates by frame.
- Fit: the next temporal pass folds the accumulator into statistics carried at half weight, then one M-step per cell
  for two vMF lobes (Banerjee et al. 2005 concentration, as Ruppert et al. 2020). Cells unwritten for 64 frames free.
- Guide: the camera hit's bounce, on rough (0.4+) reused surfaces in a cell fitted from 8+ samples, draws from the
  mixture with probability 0.5 (the paper's alpha) and from the BSDF otherwise; the density recorded for the initial
  reservoir and the emission MIS is the one-sample MIS mixture, the throughput BSDF times cosine over it.
- Hybrid samples are off while guiding: a replay elsewhere would not reproduce the per-cell sampling.
- Review fix (Valence, 5 Dec): guiding is decided once per camera hit before it shades its lights
  (rt_pt_guide_prepare()), so the emissive and sky light samples' MIS weights use the same mixture density as the
  bounce (rt_pt_continuation_pdf()); the power heuristic weights sum to one again. The mixture branch is drawn before the
  BSDF and counts as a diffuse bounce. 64 spp, guiding off / on: night with bulbs (lamp-lit 20% of pixels) 116.90 /
  116.96, canopy (sky-lit) 144.39 / 144.39; the unfixed build was as close here, so the bias was below what these
  shots can show at this resolution.

Results (lavapipe 480x270, 16 frames, 1 spp): reuse off byte-identical (room, canopy). 64 spp means unchanged (night
83.16 against 83.16, metal room 9.60 against 9.62), so no bias.

| Shot | step 4 | guiding on |
|---|---|---|
| Metal room, Enhanced on | 24.73 dB | 25.03 dB |
| Night street (--bulbs=0) | 28.12 dB | 28.14 dB |
| Canopy | 25.57 dB | 25.54 dB |

The gain is small here. At 480x270 about half the rough surfaces' cells hold too few kept samples to guide (1080p puts
16 times more in each); a longer memory (0.8) and a lower threshold (4) changed nothing. These shots' indirect light is
not the hard case the paper targets (light through a narrow gap, as Veach Ajar). The 4090 A/B at 1080p decides; the
cost is one cell lookup and one mixture evaluation per camera hit, a splat per pixel and a fold per cell.

## Reuse memory: packed reservoirs

Reservoirs are read many times a pixel each frame (temporal, three pair partners, the spatial pass, the duplication
taps), so their size is bandwidth. RTXDI packs its ReSTIR GI reservoir into 32 bytes with radiance in 32 bits
(RTXDI-Library, ReSTIRGIParameters.h, RTXDI_PackedGIReservoir). Ours went from 16 to 13 uints: radiance and a hybrid
sample's contribution as RGB9E5 (EXT_texture_shared_exponent; rounded to nearest, so a sample stored again frame after
frame does not drift), M, age, the rough and hybrid bits and the stagnancy (15-bit unorm) in one word. Deliberate
limit: RGB9E5 tops out at 65408, so a hybrid sample's contribution F is clamped there on store, while the store's
has-check tests only L; that matches the 60000 clamp on L, and a pixel brighter than that is a firefly either way. 36 bytes a pixel
over the three slots (75 MB at 1080p). Ward's LogLuv32, RTXDI's format, was tried first: its chromaticity steps land
outside the gamut on saturated light and clamping them darkened the 1 spp night street by 0.4% (mean 82.04 against
82.35). With RGB9E5: night 28.10 dB / 82.35 (before 28.12 / 82.35), metal room 24.70 (24.73), canopy 25.57 (25.57),
night 64 spp mean 83.16 (83.16). Reuse off byte-identical.

The per-pixel surface record (written by the camera hit, read by every reuse pass that shades or shifts to the pixel)
went from 35 to 30 uints: the coat fields go (rt_pt_x1_eligible() keeps coated surfaces out of reuse, so
rt_ir_surface() sets no coat), the roughness is stored once, and halves share words (F0 with the motion offset's z,
the diffuse and specular modes with the energy compensation's b, the shadow-ray offset's z with the transmittance's
b). What a sample's light added stays float, since raygen subtracts it exactly; a half could overflow on a bright
lamp. 1 spp night 28.14 dB / 82.35, enhanced night 23.99, metal room 24.70, canopy 25.56; reuse off byte-identical.
Total reuse memory: 300 bytes a pixel (622 MB at 1080p, 276 MB at 720p internal).

## Reuse under environment fog

Until 8 Dec the reuse turned itself off under any environment fog, as it does where the first bounce segment can
scatter: a reconnection from x1' to x2 would skip a scattering event on the segment. True media need their own
treatment (Lin, Wyman and Yuksel, "Fast Volume Rendering with Spatiotemporal Reservoir Resampling", SIGGRAPH Asia
2021: transmittance along the shifted segment in the target, and volume vertices as reconnection points), so gas
volumes and a camera in water stay excluded. Environment fog is different here: the fork fogs a segment by Godot's
analytic fog from the camera to the segment's end (apply_segment_fog(), rt_fog_at()), and a bounce ray's sky by
direction (rt_sky_bounce_radiance()). On the bounce segment that is inscatter(x2) + T(x2) L_out(x2), a function of
x2 alone, so it is part of the light x2 sends: the recorded L already holds it and a reconnection shift, which keeps
x2, carries it exactly (GRIS needs the shifted path's contribution, which is unchanged). The camera segment's fog is
in the pixel's throughput before x1, which the reuse multiplies its result by. The storm meadow (grass bench) has
distance fog on, so the meadow A/B ran the reuse off in every shot before this.

Lavapipe, 480x270, 16 frames, 1 spp, against 256 spp: room under --fog=0.08 30.55 dB off, 32.51 on; night street
under --fog=0.03 29.98 off, 34.26 on. Room 64 spp mean 125.90 on and off (no bias). Reuse off byte-identical.

## Temporal fallback at disocclusions

At 1 spp and a reduced internal resolution, the pixels a moving camera uncovers start with no history, and their
reuse rests on the fresh sample and three partners. NVIDIA RTXDI 3.2 (ChangeLog, ReSTIR GI temporal resampling in
RTXDI-Library Include/Rtxdi/GI/TemporalResampling.hlsli, and now ReSTIR DI) adds a fallback: when the reprojection
search fails, it takes last frame's reservoir at the same pixel (zero motion), its position permuted within 4 x 4
blocks by one offset a frame (RTXDI_ApplyPermutationSampling) so disocclusions show no repeating pattern, and skips the
surface similarity test, on the reasoning that the surface which covered the pixel often saw the same light.

Ours (rendering/pathtracing/indirect_reuse_temporal_fallback, bit 6 of the reuse state, off by default) does the same
in the temporal pass, after the dual motion vectors fail, with two differences. RTXDI's GI temporal pass traces no
visibility for it; ours goes through the same generalized RIS combine as any history, which traces both shifts, and
since the surface differs, only samples that reconnect anywhere are taken (rough points, lights, the sky) and only
those shift back (the combine's p_any_shift, as in spatial reuse), so it stays unbiased. And its confidence is capped
at 1, the fresh sample's (GRIS allows any confidence weights): with RTXDI's full history cap the borrowed sample
outweighed the fresh one twenty to one.

Lavapipe, night street panning, 960x540 output at internal scale 0.5, 16 frames, 1 spp, against the still end view at
256 spp (whole frame / the 15% strip the pan uncovers at the right): 0.25 m a frame, reuse 30.86 / 40.17 dB, fallback
30.90 / 41.00 (cap 4: 30.73 / 41.62; full cap: 30.21 / 40.40); 0.08 m a frame, 30.25 / 36.68 and 30.28 / 36.77. Two
runs of the same reuse line agree within 0.01 dB. 32 spp means equal with and without (70.21), so no bias.

## Spatial pass: each reservoir keeps its own target

On the 4090 the spatial pass costs the most of the three reuse passes (about 5 ms at 1080p, tier 3) though it traces
no ray: per pixel about 11 BSDF or light evaluations (with three partners: the canonical sample here, each partner's
sample here and at its own surface, the canonical sample at each partner's surface, and the canonical sample again
for its shading). Two of those repeat known values: each partner's target at its own surface was computed by the pass
that chose its sample, and the canonical sample's here twice. RTXDI's ReSTIR PT keeps a reservoir's targetFunction for
this (RTXDI-Library PT/SpatialResampling.hlsli); its DI pairwise code notes that naive reuse of the stored target was
buggy there (DI/PairwiseStreaming.hlsli), so ours keeps exactly what rt_ir_target_own() would give: a light sample's
target with its transmittance, a bounce's without (the combine's chosen target divided by the transmittance), in the
reservoir word only hybrid samples used (-1 where unknown: the trace's, which the temporal pass evaluates). The
canonical sample's colour here is evaluated once, for its target and its shading.

Lavapipe per-pass timestamps (480x270, 1 spp, reuse on, average over frames): spatial pass metal room 39.8 -> 34.5 ms,
canopy 38.8 -> 36.6, night street 55.0 -> 35.6 (that run's old number includes a cold start); images within 0.02 dB;
64 spp means unchanged (night 83.17, metal room with Enhanced 10.99). Reuse off byte-identical.

## Temporal pass: visibility shortcut

The temporal pass traced two rays a pixel: last frame's sample from this surface and this frame's sample from last
frame's surface. Shipped practice skips them for history of the same surface: ReSTIR GI (Ouyang et al. 2021) and
RTXDI's ReSTIR GI temporal pass trace no temporal visibility at all, and RTXDI's ReSTIR DI temporal pass has an
optional shortcut (enableVisibilityShortcut) that skips its ray when the history's sample was tested at that pixel
last frame (RTXDI-Library DI/TemporalResampling.hlsli). Ours (rendering/pathtracing/indirect_reuse_temporal_visibility_
shortcut, bit 7 of the reuse state, off by default): with history of this same surface (not the fallback, not dual
motion vectors, no hybrid sample), the combine takes the transmittances given (as from the pair pass): 1 for a
bounce, the stored transmittance for a light sample. Every sample we store was seen from its own x1 when chosen (a
fresh path, or a shift whose ray was traced), which is the condition RTXDI's shortcut asks for. What it gives up: an
occluder moving between the frames leaves its old shadow on that sample for a frame.

Lavapipe, 480x270, 1 spp, 16 frames: temporal pass 38.4 -> 23.8 ms (night street), 35.9 -> 22.7 (canopy), 40.1 ->
38.5 (metal room with Enhanced, where the duplication count's 16 taps dominate); images within 0.03 dB; 64 spp means
unchanged (night 83.17; metal room 11.00 against 10.99). Reuse off byte-identical. A scene with a moving occluder is
the PC check (lavapipe timings of the other passes vary by 10-20% between runs).

## Neighbour selection by compatibility

Junkins, Kettunen, Lin, Ramamoorthi and Wyman (HPG 2026, best paper) pick ReSTIR's spatial neighbours from a pool of K
candidates in proportion to a G-buffer score, h = exp(-|x - y| / s) max(n_x . n_y, 0)^beta, with s = sqrt(Omega d^2 / pi)
the world radius of solid angle Omega at the hit distance d (Omega = 0.05 sr, beta = 8). Since the choice reads only the
camera hits, never the samples, GRIS stays unbiased. They report SMAPE down 6 to 29% and temporal covariance down 22 to
49% for 2 to 5% more frame time, with early stopping (take a candidate scoring over 0.5 at once), and recommend 8 <= K
<= 32 and a radius of 30 to 100 px once neighbours are chosen this way (wider reuse trades the extra correlation back).
Their code (github.com/orion-junkins/ReSTIR-CGNS) draws free neighbours from a disk.

Our spatial reuse is paired (ReSTIR PT Enhanced): partners come from pairing tables so a pair's two shifts are traced
once. The paired version (rendering/pathtracing/indirect_reuse_neighbor_selection, bit 4 of the reuse state, off by
default): eight tables (the three plain ones at R = 16 px, five more at R = 30 px); the temporal pass scores each
pixel's partner in every table and keeps three, visiting the tables in one order a frame for all pixels and keeping the
first scoring 0.5 or more, then drawing the rest by weighted reservoir sampling (see the rework below). The
pair pass traces a pair when either pixel kept it, so on open surfaces both keep the same tables and the rays are those
of plain paired reuse; only along edges and on small objects does a pixel pay for a partner its partner did not
choose. Memory: 17 instead of 6 uints a pixel of pair transmittances (44 bytes more), only while on. Reuse off byte-identical.

Lavapipe, 480x270, 16 frames, 1 spp against the references: night 28.83 dB (selection off 28.11), metal room with
Enhanced 24.86 (24.70), canopy 25.60 (25.56); night 64 spp mean 83.164 against 83.163 off (57.8 dB apart), so no bias.
The night street gains most: pixels at the walls' and kerbs' edges stop losing partners to the plane test. Frame cost
needs the 4090 (the pair pass's extra rays at edges, and eight scores a pixel in the temporal pass).

### Cost on the 4090 and the rework (7 Dec)

Tier 3 on the 4090 (fork pc-results/tier3_7dec.md, 1080p, RR): every scene 4 to 14% slower with selection on, the
temporal pass +0.8 to 0.9 ms, the pair pass +1.1 to 2.1 ms (+58 to 91%), the spatial pass +0.8 to 1.0 ms. The paper's
own figures (Table 1, Fast: K = 32, R = 30) are 0.1 to 0.3 ms for the selection pass and 1.3 to 4.4% a frame, most of
it in the spatial pass, which now does the reuse the binary test used to skip, and in the cache misses of the wider
radius (section 7.3). Where ours paid more:

- Reads. Each score read three places (the partner's share and normal in its record, x1 in its slot); the paper reads
  one G-buffer tap. Now one 16-byte read: x1 and n1, words 0 to 3 of the partner's slot. A pixel with no surface
  stores an empty reservoir at x1 = 1e30 there (rt_ir_write_initial()), which also stops that slot handing an older
  frame's reservoir to next frame's history and duplication count.
- Early stopping. The paper stops once M candidates score over 0.5; ours scored all eight tables always. Now it stops
  at the third good one, so open surfaces read three or four partners, not eight.
- The pair pass traces a pair when either pixel keeps it, so pixels that disagree pay for both choices. The score was
  asymmetric (each pixel's falloff radius from its own hit distance) and the fill kept each pixel's best. Now the
  radius comes from the nearer of the two hits (the other's distance from the camera position x + V d, no extra read),
  so both pixels score a pair alike, and the fill draws by A-ES keys log(u) / h (Efraimidis and Spirakis, the
  algorithm the paper uses for M > 1) with u hashed from the pair, so both pixels rank it alike too.
- The fill drew the best partner every frame, deterministic for a still camera: the same pairs exchanged samples
  frame after frame. The paper draws in proportion to the score (weighted reservoir sampling); now ours does.

- Warp divergence. Counted on lavapipe (960x540, debug build): a pixel takes part in 3.3 traced pairs on average
  with selection (night street, canopy; 3.0 in the closed metal room) against 3 without, so the pair pass traces only
  about 10% more rays; old and new choices alike within 2%. Its +60 to 90% came from the loop: the trace sat inside the
  loop over eight tables, and a warp steps through every table any of its lanes traces, most lanes idle in each (three
  rounds without selection, up to eight with it). Now each pixel first lists the pairs it traces, then traces its
  k-th pair in round k, so a warp's lanes trace together; the spatial pass walks its kept tables the same way. ReSTIR
  PT Enhanced (section 6.2.2) compacts replay pairs against the same divergence.

The canopy shot under RR (tier 3, canopy_sel) showed a saturated white floor patch, worst tile 4.4 dB; canopy_on did
not. Not reproduced on lavapipe (640x360 and 960x540, 40 frames, with RR's decorrelation branch forced on and a debug
build flagging non-finite and over-20 values: 2 non-finite pixels in both runs, at the same places; firefly counts
alike), so it is GPU or RR side. The rework removes the deterministic fill, the likeliest feedback path; the PC batch
repeats canopy_sel twice and once with the radiance cache off to tell a rare event from a selection fault.

## The duplication cap's price on raw images

The Enhanced rules lose about 4 dB on the 1 spp night street (23.99 against 28.12). A/B on lavapipe (480x270, 16
frames): all of it is the duplication cap (section 5 of the paper, c_cap = lerp(20, 1, D^0.1)); without it, Enhanced
scores 28.11 (the footprint test alone changes nothing here: 24.02 with the old fixed roughness rule instead). With
the camera panning 8 cm a frame: 23.60 with the cap, 25.24 without (reference: the still end view at 256 spp). The
paper accepts this on purpose: the cap shortens history where copies of one sample cover the neighbourhood, which
raises raw noise and darkens slightly (theirs: 3.25% mean energy loss; ours: night mean 82.20 against 82.36), so that
the denoiser sees no blotches. Whether it pays off is a question for Ray Reconstruction's output, which lavapipe cannot
run. rendering/pathtracing/indirect_reuse_duplication_cap (default on, bit 5 of the reuse state = off) lets the 4090
batch compare both under RR (pc-jobs/next-batch-restir.md).

### Counting copies by identity (8 Dec)

The paper counts copies by comparing the random seeds stored for random replay (section 5: "the samples are shifted
copies from the same initial candidate"). Ours compared the sample instead: the same light and the same light numbers
u, or x2 within a centimetre. A point light (radius 0.01 m or less) draws no numbers, so u is (0, 0) for every sample
of it, and every neighbour that picked the same lamp counted as a copy. A debug image of the night street (Enhanced, 8
frames) showed the old count matching at most light-sample pixels where no copy existed. The count was most of the
-4 dB above. Each new candidate now gets an identity when it is made (rt_ir_sample_id(): a hash of the pixel's random
state that draws nothing from it), kept in reservoir word 12, which only hybrid samples used (their path seed, which
serves the same). Every shift copies it; rt_ir_store() writes 0 for an empty reservoir. A tap then reads one word
instead of up to eight. Lavapipe, 480x270, 1 spp, 16 frames, Enhanced:

| Shot | Old count | Identity |
|---|---|---|
| Night street, still | 24.00 dB, temporal pass 44.5 ms | 28.04 dB, 42.7 ms |
| Night street, panning 8 cm a frame | 23.57 dB, 95.0 ms | 26.92 dB, 39.6 ms |
| Metal room | 24.70 dB, 67.8 ms | 24.72 dB, 45.7 ms |

Panning, the cap now beats no cap (25.24 dB): it does the job the paper meant. Metal room 64 spp mean 11.00 (10.99
before), night mean 82.20 (82.28 before); reuse off byte-identical.

## Spatial radius at a third of the resolution (8 Dec)

The light-cache tie-in that Cyberpunk and the RTX path tracers use (SHaRC: end paths in a hash radiance cache) is
already here: paths end in the radiance cache at every bounce (PR 440, 449), and the reuse's x2 light is what the
cache returned. At RR 0.333's internal size the question left was the spatial radius, which is in internal pixels (16
px; Enhanced uses 30 px at 1080p and warns that a small radius raises correlation). Lavapipe, 960x540 output at scale
0.333, 1 spp, 16 frames, against 256 spp at the same scale: night street off 22.03 dB, reuse at 8 / 16 / 24 px 31.25
/ 30.28 / 29.29; canopy 26.31 / 26.96 / 26.85. Neither direction wins both, and raw PSNR cannot see the correlation a
small radius brings under Ray Reconstruction, so the radius stays 16 px. Reuse at a third of the resolution is worth
+8 dB on the night street.

## Fewer partners for settled pixels (8 Dec)

Setting `rendering/pathtracing/indirect_reuse_adaptive_neighbors` (off; state bit 15). On lavapipe the reuse passes
cost more than the trace (night: trace 125 ms, temporal 45, pair 63, spatial 67), unlike the 4090-class split in ReSTIR
PT Enhanced (Lin, Kettunen and Wyman, I3D 2026, Table 1: spatial 3.4 ms of 13 after paired reuse). RTXDI-Library's
DI spatial resampling sets the neighbour count from the history: `numDisocclusionBoostSamples` while the reservoir's
M is under `targetHistoryLength`, `numSamples` after (DI/SpatialResampling.hlsli; defaults 8, 2 and 0, so the boost
is off by default). Here the other way round: a pixel whose temporal reservoir holds RT_IR_SETTLED_M candidates keeps
RT_IR_SETTLED_TABLES of its pairing tables; a pair is traced when either pixel keeps it. The count reads M only, and
pairwise MIS weighs the candidates each pixel has, so it stays unbiased by construction (not shown by a test: in a short 64 spp run few pixels reach M 20).

Lavapipe, 480x270, 24 frames, 1 spp (pair + spatial ms, PSNR):

| Variant | Night | Canopy | Panning (960x540, scale 0.5) |
| --- | --- | --- | --- |
| 3 partners (reuse on) | 131 ms, 27.98 dB | 132 ms, 25.59 dB | 469 ms, 30.89 dB |
| 1 partner from M 8 | 81 ms, 26.08 dB | 94 ms, 25.42 dB | 350 ms, 28.56 dB |
| 2 partners at M 20 (kept) | 112 ms, 27.26 dB | 112 ms, 25.56 dB | 377 ms, 30.09 dB |

The kept variant cuts the two passes 13-20% for 0.7-0.8 dB on night and panning (canopy flat). Raw 1 spp PSNR
overstates what Ray Reconstruction shows; the 4090 lines under RR decide. Means at 1 spp follow the noise through the
tonemap (reuse off 80.0, on 82.4, reference 83.2; at 64 spp off and on both 83.17), so a lower mean with fewer
partners is noise, not bias.

Where the spatial pass's time goes (lavapipe, night, an experiment build, not kept): with no rays of its own it still
costs about as much as the pair pass. Skipping its two target evaluations a partner (the canonical sample at the
partner, the partner's sample here; the pair pass evaluates both already, inside rt_ir_shift_vis(), and keeps only
the transmittance) saved about 10 of 55-60 ms. Keeping those targets from the pair pass would need about 48 B more a
pixel (float RGB and a luminance per table) for a 15-20% cut of that pass; left for the 4090 per-pass numbers.

## Reconnections through translucent leaves (8 Dec)

The 4090 meadow stills with reuse on under RR (8 Dec, on_050/on_033) showed near leaves and the far grass saturated
white where reuse off was dark. Cloud repro: the showcase canopy with its leaves given a ShaderMaterial with a
vertex() function and BACKLIGHT (as the meadow's wind-shader foliage): floor mean 98 with reuse on against 59 off and
61 for a 128 spp reference. No history: 60. History capped at 2 frames: 71. Without vertex() or without BACKLIGHT: 61.
Leaves still or swaying: the same.

Cause: the reuse traced its reconnection visibility with the light shadow ray, which lets light through translucent
and backlit surfaces (coloured shadows; such materials run the any-hit shader). For a reconnection x1 -> x2 a leaf on
the segment means a different path, which the trace already follows through the leaf's transmission, so the light
behind the leaf was counted twice, and temporal reuse kept such samples for up to 20 frames. Fix: a reconnection to a
surface or the sky passes only when the segment is clear (a light's sample keeps the coloured shadow, as the trace's
own light sample does). Canopy repro 60 against reference 61, swaying or still; night 28.16 dB, canopy 25.55 (25.57
before), metal room unchanged.

Also for moving geometry: last frame's reservoir is shifted only if its point x2 still lies on a surface (a short ray
across x2 must meet one), since a point left in the air by a leaf that moved would pass the visibility ray. ReSTIR
BDPT (Hedstrom et al., TOG 2025, section 2.4) moves the reconnection vertex with its geometry instead; Kajiya
(Embark) re-traces its reservoirs' rays every third frame and lowers M where the radiance changed. Moving x2 with its
instance is the better fix for history under motion and is not built yet.

## Hybrid shift and the every-bounce radiance cache

With the radiance cache at every bounce (rendering/pathtracing/radiance_cache_every_bounce, on by default on main) the
hybrid shift never fires: a hybrid x2 must be at least RT_IR_MIN_ROUGHNESS = RT_RC_MIN_ROUGHNESS = 0.4 rough, so its
path ends in the cache there and never reaches x3. Counted on lavapipe (Enhanced, 1 spp, 4 frames): 0 pixels with a
hybrid sample with every bounce on; 0.59% (glossy metal room) and 0.17% (night street) with the first-bounce cache.
The two exclude each other by one per-frame check (rt_pt_hybrid_possible(): Enhanced, no guiding, no every-bounce
cache); when it fails the trace skips x2's hybrid record, and since the reuse passes replay hybrid samples only, they
trace no replay. Checks: reuse off byte-identical to main; metal room 1 spp 24.74 dB (every bounce) and 24.73 dB (first
bounce), night 23.98 dB, as before; metal room 64 spp with hybrids active mean 9.62 (reuse off 9.56).

## Sources

- Lin, Kettunen and Wyman, "ReSTIR PT Enhanced: Algorithmic Advances for Faster and More Robust ReSTIR Path
  Tracing", Proc. ACM Comput. Graph. Interact. Tech. 9(1), 13, I3D 2026.
  research.nvidia.com/labs/rtr/publication/lin2026restirptenhanced
- Efraimidis and Spirakis, "Weighted random sampling with a reservoir", Information Processing Letters 97(5), 2006
  (A-ES; Efraimidis 2015 in the encyclopedia version the CGNS paper cites).
- Junkins, Kettunen, Lin, Ramamoorthi and Wyman, "Compatibility-Guided Neighbor Selection for ReSTIR", Proc. ACM
  Comput. Graph. Interact. Tech. 9(4), 52, HPG 2026. research.nvidia.com/labs/rtr/publication/junkins2026compatibility
- Lin, Kettunen, Bitterli, Pantaleoni, Yuksel and Wyman, "Generalized Resampled Importance Sampling: Foundations of
  ReSTIR", ACM TOG 41(4), SIGGRAPH 2022.
- Bitterli, Wyman, Pharr, Shirley, Lefohn and Jarosz, "Spatiotemporal reservoir resampling for real-time ray tracing
  with dynamic direct lighting", ACM TOG 39(4), SIGGRAPH 2020.
- Ouyang, Liu, Kettunen, Pharr and Pantaleoni, "ReSTIR GI: Path Resampling for Real-Time Path Tracing", HPG 2021.
- Wyman and Panteleev, "Rearchitecting Spatiotemporal Resampling for Production", HPG 2021.
- Zeng, Liu, Yang, Wang and Yan, "Temporally reliable motion vectors for real-time ray tracing", Computer Graphics Forum 40(2), Eurographics 2021.
- "RGB ReSTIR" preprint, GRIVAPP 2026, webpages.tuni.fi/vga/publications/RGB_ReSTIR_GRIVAPP2026_preprint.pdf.
- Zeng, Kettunen, Wyman, Wu, Ramamoorthi, Yan and Lin, "ReSTIR PG: Path Guiding with Spatiotemporally Resampled
  Paths", SIGGRAPH Asia 2025 Conference Papers, doi:10.1145/3757377.3763813.
- Ruppert, Herholz and Lensch, "Robust Fitting of Parallax-Aware Mixtures for Path Guiding", ACM TOG 39(4), SIGGRAPH 2020.
- Banerjee, Dhillon, Ghosh and Sra, "Clustering on the Unit Hypersphere using von Mises-Fisher Distributions", JMLR 6, 2005.
- Jakob, "Numerically stable sampling of the von Mises Fisher distribution on S2", technical note, 2012.
- Larson, "LogLuv encoding for full-gamut, high-dynamic range images", Journal of Graphics Tools 3(1), 1998.
- OpenGL EXT_texture_shared_exponent (RGB9E5), Khronos registry, 2008.
- Duff, Burgess, Christensen, Hery, Kensler, Liani and Villemin, "Building an Orthonormal Basis, Revisited", JCGT 6(1), 2017.
- Hedstrom, Kettunen, Lin, Wyman and Li, "ReSTIR BDPT: Bidirectional ReSTIR Path Tracing with Caustics", 2025.
- NVIDIA RTXDI SDK ChangeLog 3.0.0 and 3.1.0 (github.com/NVIDIA-RTX/RTXDI).
- Clarberg, "Fast Equal-Area Mapping of the (Hemi)Sphere using SIMD", Journal of Graphics Tools 13(3), 2008.
- Clarberg, Jarosz, Akenine-Moller and Jensen, "Wavelet Importance Sampling", ACM TOG 24(3), SIGGRAPH 2005.
- NVIDIA Falcor, Rendering/Lights/EnvMapSampler (hierarchical importance map), Utils/Math/MathHelpers.slang.
- Pharr, Jakob and Humphreys, "Physically Based Rendering", 4th ed., 2023, 12.6 (infinite area lights) and 13.4.
- Veach, "Robust Monte Carlo Methods for Light Transport Simulation", PhD thesis, Stanford, 1997 (power heuristic).
