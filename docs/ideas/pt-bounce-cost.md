# Path tracer bounce cost: material LOD and ending paths in the radiance cache

Plan note, 6 Dec 2026, written before the code. Part of the 60 fps path tracing roadmap
([realtime-path-tracing-budget.md](realtime-path-tracing-budget.md)): the trace is about 173 ms on the 4090 at the
realtime view against a 7 ms budget. This note covers what a path pays after its first surface: the materials it
runs at bounce hits and how early it stops. Sampling (ReSTIR) and geometry (LOD, Mega Geometry) have their own notes.

## What a bounce hit costs today

Every closest hit runs the whole material of the surface it reaches, whatever the path's depth:

- A `ShaderMaterial` runs its own `fragment()` in its hit group (`RT_CUSTOM_HIT_GROUP`,
  `raytracing_custom_fragment_inc.glsl`). `TerrainMaterial3D` is one: a generated shader of several thousand lines
  (layer blend, hex-tiled scan taps, up to four projection planes on faces, detail normals, grain, glints, snow,
  wetness, cover map). The raster split measured it at about 97 ms of a 194 ms frame; in the path tracer it runs
  again at every bounce that lands on the ground.
- A `StandardMaterial3D` runs the shared material code in the default hit group: layers, snow, ground grain and
  glints, mud, wetness, as far as the material's features compile in (scene feature elision, RT_FLAGS bits 11-17).
- The radiance cache (PR #110, `raytracing_radiance_cache_inc.glsl`, SHaRC style) ends most first-bounce paths on
  rough surfaces, but only in `shade_and_bounce()`, after the material has run: its test needs the surface's
  roughness. So every path the cache ends still pays the full material at its last hit and only saves the light
  sampling and the rays after it.

## What shipped path tracers do

- **End the path in a cache, and do not shade where it ends.** NVIDIA's Spatial Hash Radiance Cache (SHaRC, RTXGI
  SDK, [integration guide](https://github.com/NVIDIAGameWorks/Spatial-Hash-Radiance-Cache/blob/main/docs/Integration.md)):
  a small share of paths ("only 4% of the original paths per frame", a random pixel per 5x5 block) trace in full
  and write every vertex they pass; every other path, at each hit past the primary one, asks the cache and
  "terminates the path immediately" on success; a segment shorter than a voxel keeps tracing; a glossy lobe uses
  the cache only once its cone (from roughness squared) is wider than a voxel. Cyberpunk 2077's Overdrive mode and
  the Doom and Witcher 3 path tracers end their indirect paths this way ([other-engines.md](other-engines.md),
  [witcher3-remaster.md](witcher3-remaster.md)); Indiana Jones' jungle reports its SHaRC update at 1.99 ms to
  0.89 ms with opacity micromaps ([opacity-micromaps.md](opacity-micromaps.md)).
- **When to end: the path's spread.** Müller, Rousselle, Novák, Keller, "Real-time Neural Radiance Caching for Path
  Tracing" (SIGGRAPH 2021, [arXiv 2106.12372](https://arxiv.org/abs/2106.12372)): end a path once its area spread
  a(x1...xn) = (sum over i of sqrt(|x(i-1) - x(i)|^2 / (p(w_i) |cos theta_i|)))^2 passes c times the primary
  footprint a0 = |x0 - x1|^2 / (4 pi cos theta1), with c = 0.01. Training paths ("typically under 3%") extend a few
  vertices and every one of their vertices is a training target. The cache's inputs are position, direction,
  normal, roughness and the two reflectances: it needs a material at the vertex it ends on, but only those.
- **Cheaper materials for ray-traced hits.** Unreal's Ray Tracing Quality Switch Replace node "replaces entire
  parts of your Material logic to lower the cost" of ray-traced hits; Epic's example drops the normal map and
  simplifies roughness ([Hardware Ray Tracing tips](https://dev.epicgames.com/documentation/en-us/unreal-engine/hardware-ray-tracing-tips-and-tricks-in-unreal-engine)).
  Lumen goes further: its reflection and GI rays read material and light from the Surface Cache ("used to quickly
  look up lighting at ray hit points"), captured per mesh, "significantly faster" than hit lighting
  ([Lumen technical details](https://dev.epicgames.com/documentation/unreal-engine/lumen-technical-details-in-unreal-engine)).
  For terrain the baked counterpart is a runtime virtual texture of the blended layers (Far Cry 4, GDC 2015;
  Unreal RVT), which the optimisation thread is building for raster and which bounce hits can then read.
- **Texture LOD by ray cone.** Akenine-Möller et al., "Texture Level of Detail Strategies for Real-Time Ray
  Tracing" (Ray Tracing Gems, 2019) and "Improved Shader and Texture Level of Detail Using Ray Cones" (JCGT 2021):
  past a rough bounce the cone is wide, so the mips are coarse. The fork already traces cones
  (`rt_texture_cone`, `RAY_FOOTPRINT`); the cost left is the shader's instruction count, not texture bandwidth.

### Newest work (2024 to 2026)

- **Shipped:** Doom: The Dark Ages' path tracing update (June 2025) uses SHaRC
  ([PC Optimized Settings](https://pcoptimizedsettings.com/doom-the-dark-ages-to-get-path-tracing-nvidia-radiance-cache-in-june/));
  Indiana Jones and the Great Circle pairs SHaRC with SER and live-state cuts, its TraceMain pass 4.08 to 3.08 ms on
  an RTX 5080 at 4K DLSS RR Performance
  ([NVIDIA, 2025](https://developer.nvidia.com/blog/path-tracing-optimization-in-indiana-jones-shader-execution-reordering-and-live-state-reductions/));
  Half-Life 2 RTX (RTX Remix, March 2025) ships the Neural Radiance Cache, "up to 15% faster"
  ([NVIDIA](https://www.nvidia.com/en-au/geforce/news/rtx-remix-half-life-2-rtx-demo-launching-march-18/)). Ending
  paths in a world-space cache is the standard of every shipped real-time path tracer since 2023; no newer shipped
  title has replaced it.
- **Material cost itself:** Zeltner et al., "Real-Time Neural Appearance Models" (ACM TOG 2024,
  [arXiv 2305.02678](https://arxiv.org/abs/2305.02678)): a layered material baked into a small network decoded inline
  in a real-time path tracer, "over an order of magnitude faster than non-neural layered materials". The terrain's
  layer stack is that kind of material; it needs tensor-core inference in the hit shader (cooperative vectors), which
  the fork's Vulkan path does not have yet, so it is listed, not planned.
- **Glossy paths:** "Neural Caching of Prefiltered Radiance for Specular Lighting" (2026,
  [arXiv 2610.11702](https://arxiv.org/abs/2610.11702)) caches what glossy lobes see, the paths our cache leaves
  alone under roughness 0.4. A later step if glossy bounces show up in the PC heatmap.

The fork already gives shaders what Unreal's switch gives materials: `RAY_IS_PRIMARY`, `RAY_IS_DIFFUSE`,
`RAY_IS_SINGULAR`, `RAY_BOUNCES` and `RAY_FOOTPRINT` are fragment built-ins in the path tracer. No ground or plant
material uses them for a cheaper branch yet.

## Plan

1. **Read the cache before the material** (built first, generic, no image change by design). In the closest hit,
   right after the hit's position and geometric normal are known, a first-bounce hit that passes every test of
   today's cache read except roughness reads its cell and ends there, so neither the material nor the light
   sampling runs. Roughness is answered by the cell: every first-bounce path that does run its material (training
   pixels, stamped cells, cells still learning) stamps the cell when it meets a surface there too shiny to cache
   (roughness under 0.4); a stamped cell is read only after the material, as today, for 64 frames. Peel layers,
   caustic photons, DLSS guide rays and indirect reuse's first bounce still run the material. With the cache off,
   nothing changes (byte-identical). With it on, the cells and values are the same as today's late read; the
   difference is a shiny surface in a cell no path has stamped yet (a cell needs 4 rough samples before any read,
   so this lasts a frame or two where a puddle appears). `rendering/pathtracing/radiance_cache_before_material`
   (rt_param 107, default on) turns the early read off for A/B and parity checks (Valence review, PR 440). The hit
   looks its cell up once, before the material, and the late read uses that same lookup, so the hit shader holds one
   cache read whichever way the path goes: a second copy (its own probe loop, a full payload unpack and repack)
   slowed the whole trace pass about 6% on lavapipe even when switched off. A shiny mark is one store into the entry
   the lookup found; a cell with no entry has nothing to read yet. `TerrainMaterial3D.bounce_lod` (default on) is
   step 2's switch. Merge note: with PR 439, the early read also needs `!rt_pt_replaying()` (replay passes must
   shade x2).
2. **Material LOD after a diffuse bounce, by the path's footprint** (shader LOD by ray cones, Akenine-Möller et al.
   JCGT 2021, with NRC's area spread). The ray cone keeps the eye's spread over bounces, right for mirrors but far
   too fine for what a diffuse bounce's sample stands for: one segment's spread is d^2 / (p cos) with p at most
   1 / pi, so at least the segment's length across. A new fragment built-in, `RAY_PATH_FOOTPRINT`, is the cone's
   footprint widened to the segment's length after a diffuse scatter (0 in raster). `TerrainMaterial3D` takes
   it as the floor of every footprint it already filters by (texture gradients, slope bands, height blend band, cliff
   relief, erosion detail, rock detail, grain cover, snow glints) on such hits, so each feature fades to the mean
   it already fades to from afar: means kept by the features' own filtering, no hand-made cheap copy to drift from
   the full one. Camera rays and paths whose last scatter was specular get 0, so their footprint and the image are
   unchanged (byte-identical primary hits); mirror and water reflections keep full detail. Where the fade reaches
   zero the features' existing guards skip their work; more such guards follow where the PC heatmap shows cost.
   Later the bounce hits read the terrain virtual texture instead.
3. **SHaRC's training and query rules.** Record every vertex of a training path (each gets the light of its own
   suffix), let training paths themselves end in the cache past the first bounce (multi-bounce light for the cost of
   one), then train fewer pixels (1 in 16 or SHaRC's 1 in 25 instead of 1 in 8). Query at every non-primary hit,
   not only the first bounce, with NRC's spread test in place of the half-cell rule. This adds light that the
   bounce limit cuts today (more correct, but a visible change), so it ships behind a setting and a decision card.

   Built behind `rendering/pathtracing/radiance_cache_every_bounce` (off; RT_PARAM_RADIANCE_CACHE = 2, no new
   rt_param), from the SHaRC 1.4 integration guide (NVIDIA-RTX/SHARC docs/Integration.md):
   - Training: one pixel in 16 (SHaRC: 4% of paths, one per 5x5 block). Each training path records up to 4 rough
     vertices (SHARC_PROPOGATION_DEPTH 4), each learning its own suffix's light.
   - Training paths end in the cache past a depth drawn per pixel and frame, 1/2/3 bounces at 25/50/25%
     (SHaRC's cache resampling, round(lerp(1, 3, u))). The cells then learn light past the bounce limit.
   - Query: at every non-primary rough hit, not only bounce 1, when the path's footprint there (ray cone, or the
     segment after a diffuse scatter) covers half a cell. SHaRC continues tracing when the segment is shorter than a
     voxel and admits glossy spread 2 l sqrt(0.5 a^2 / (1 - a^2)); here the cone stands in for that.
   - The shiny-cell rule and the before-material read apply at every bounce in this mode.
   - Training paths also end in the cache wherever the bounce limits would end them (max bounces, or the second
     diffuse bounce). Without this, vertices near the limit teach their cells only their direct light, and the
     room shot came out 6% darker than the cache without every bounce instead of brighter.

Fog: the cache is off under environment fog on main; the ReSTIR branch (PR 439) keeps surface light alone in the
cells and applies each segment's fog. Step 1 applies the segment's fog the same way as the late read, so it works
there unchanged once both land.

## The ground at bounce hits (23 Dec)

Valley, path traced, 4090 (A30), standing views without plants: what follows the camera's hits costs 20 ms on the floor, 11
on the slope, 17 under the cliff. The bounce hit group already leaves the layer blend out (terrain-virtual-texture.md), and
its hits read a page; the rest of the ground's code still runs.

Others, newest first: Assassin's Creed Shadows ("Raytracing the World of Assassin's Creed Shadows", SIGGRAPH Advances 2025)
gives every hit one material description of averaged constants and at most an albedo texture, with materials of several
layers baked into atlases first and the terrain read from a world-space atlas: "speed over precision". Unreal's Ray Tracing
Quality Switch replaces parts of a material by hand for hits. Here the page is that atlas, and mirrors must keep the
detail, so only rays past a diffuse scatter take less.

Size of the ground's closest hit (RADV navi31, tools/rt_shader_stats, flags 0x2017f910), instructions and spilled VGPRs:

| Ground closest hit | full | cheap camera | bounce | past a diffuse bounce |
|---|---|---|---|---|
| before | 277,500 / 23,800 | 181,300 / 15,300 | 187,600 / 15,100 | the bounce one |
| after | 229,000 / 19,300 | 133,300 / 10,800 | 140,900 / 11,000 | 126,400 / 9,300 |

What each part takes was found by removing one at a time from the bounce hit's GLSL, on an earlier tree with the smaller
loops of pt-code-size.md in (175,200 instructions before, 130,600 after):

- The largest part was no overlay: ruts, prints, mud, standing water and the patch's own cliff relief, all behind
  `ground_deform_patch`, a uniform true only on the copy GroundSurface3D draws round the player. Now compiled in, so the copy
  has a shader of its own (more to compile where there is a GroundSurface3D) and every other pass of the ground loses that code.
- Of what is left there: the sward's ground colour 24,000, snow 7,000, vertex() again at the hit 7,500, wetness, frost,
  rime and salt 7,500, ground detail grains 3,600, glints 3,400, trails and turned soil 1,700. Noise in all of them 17,600.

Built: diffuse hit groups (`rendering/pathtracing/diffuse_hit_groups`, on). A material that reads `RAY_IS_DIFFUSE` has its
bounce group once more with it constant true (record 3 of its slot), for rays past a diffuse scatter. TerrainMaterial3D
leaves out there what is far finer than the ground one such sample stands for (its width is at least the segment's length):
the overlays' noise, their banks, clods and domes as normals, glints, the snow scan. Thresholds read through noise keep the
mean they had over it (sampled), so the light sent back stays the same.

Left: vertex() at hits whose geometry is captured is run only for its varyings; skipping its displacement needs a built-in
that says so. The sward's colour under a noise of its own (7,000).

## Tests

- Identity: `rendering/pathtracing/radiance_cache` off, byte-identical to the build before (cloud, lavapipe).
- With the cache on: PSNR against the build before at equal sample counts (the cache is not bit-repeatable, up to
  6/255 between runs, so the bar is the run-to-run spread), and the 100% crop pair.
- Cost: lavapipe frame times on a terrain shot at 1 spp; on the 4090, `--realtime` landscape and grass runs with
  `--gpu-profile` before and after, through `tools/perf_gate.py`.

## Results

Cloud (lavapipe, 480x270, 4 spp, grass bench with --terrain-material, GRASS_DIAG=nofog,nograss), head 68b66f40:

- Identity: with no terrain and the radiance cache off, PR 440 and main give byte-identical frames.
- Image: steps 1+2 on vs off, 86 to 93 dB PSNR, max 4/255. Cache on vs off is 51 dB on both main and this branch, so the early read adds no visible change beyond what the cache already does.
- Coverage: a debug build that paints early-ended paths magenta shows the early end firing over most of the ground and grassland at bounce 1; water and sky are untouched, as intended.
- Time (trace pass, median of "PT Trace Begin"): main 876 ms, both parts off 881 ms, early read on 919 ms. Lavapipe noise is about +-7%, so this says nothing either way; the 4090 A/B (pc-jobs batch-6dec, 1j, through tools/perf_gate.py) decides.
- Fog: the cache is off under environment fog on main, so step 1 only pays on fogged scenes once PR 439 (fog-aware cache) lands.

Step 3, radiance cache at every bounce (branch claude/project-thread-12zdzf-sharc, setting on by default since 7 Dec, Paulo), lavapipe
480x270:

- Identity: setting off, cache off, byte-identical to PR 440.
- Closed room (showcase --shot=room, 4 spp, 16 frames), blurred (10x10) PSNR against a 128 spp cache-off reference
  (mean 15.5): no cache 31.0 dB (mean 11.1), cache as today 33.1 dB (12.1), every bounce 35.5 dB (13.4). The first
  version, before training paths ended in the cache at the bounce limit, was 32.2 dB and darker (11.4).
- Grass bench (nofog, no grass, terrain material): within the cache's run-to-run spread (54 dB at 4 spp, 50 dB at
  1 spp); bounce 2 from open ground mostly reaches the sky. With grass on, about 1% of pixels end at bounce 2 or later.
- Time: within lavapipe noise; the PC jobs are in pc-jobs/next-batch-rc-every-bounce.md.

# Dense vegetation: fewer bounces shaded (24 Dec 2026)

**The question.** The path traced bamboo meadow takes 21.6 ms of trace on the 4090 (1920x1080, build 46c191a710); 60 fps
leaves about 8. GPU traces show the ray tracing units 16% busy and the shader cores waiting mostly for instructions: every
material's hit group carries its own copy of the lighting. So the cure is to run fewer hit shaders, not to trace faster.

**What bounces cost.** With bounces off the trace fell from 22.5 to 8.15 ms, so bounces are about 14 ms.
**So 8 ms cannot come from the bounces alone:** the camera's hit, with its light rays, already takes all of it.

**Where first bounces went**, counted in that meadow in the cloud (160x90, software driver, training density of a
1080p frame, same frame index):

| first bounces that hit | cells of 25 cm only | with cells down to 3 cm |
|---|---|---|
| ended in the cache | 61.9% | 76.8% |
| shaded: too near for the cell | 25.3% | 1.4% |
| shaded: cell has too few samples | 8.9% | 14.1% |
| shaded: no cell | 3.8% | 7.7% |

One index later the smaller cells were at 79.1% and still filling. Each of these frames holds the samples of about four
real ones.

**Built.**
1. `radiance_cache_fine_levels` (3). A cell halves until the path's footprint covers half of it. After ORCA (Greenberg,
   SIGGRAPH 2026: the smallest voxel that holds light) and SHaRC's rule that a segment must be longer than its voxel.
   Training writes the cell that a reader with the same reach looks up.
2. `radiance_cache_before_hit` (off: no gain on the 4090, below; needs shader execution reordering). The ray generation shader reads the cache from the
   hit object, before the reorder. NVIDIA's reordering whitepaper calls it early termination. Key, tests and value are the
   hit shader's own: 2,440,843 of 2,440,843 hits in the meadow named the same cell, and a closed scene where 49% of the
   bounces took the short way matched to the last bit, with fog and without (cloud, the lookup driven from a ray query, since the software
   driver has no reordering).
3. With both, `bounce_ray_rate` thins only the hits that are left to shade.

**Picture of the smaller cells.** 4,000 blades of 3 x 40 cm on 2 x 2 m, 160x90, 64 samples, against no cache with 12
bounces. First bounces ended in the cache: 16% with 25 cm cells, 77% with the smaller ones. Mean difference +0.48 and
+0.59 of 255, over 10-pixel blocks RMS 0.84 and 0.95 (no cache at 3 bounces: -0.94 and 1.08).

**Counters** (PERF_FEATURES): rt_bounce_hits, then in percent of them rt_bounce_before_hit, rt_bounce_in_hit,
rt_bounce_unlit, rt_bounce_short, rt_bounce_training. Rest: cells without enough light yet.

**Off by itself.** Before the hit: no reordering on the GPU, ORCA (`radiance_cache_per_frame`), indirect reuse,
`radiance_cache_before_material` off, procedural hits, mirror-like paths, training pixels at their first cells.

**Expected.** Shaded first bounces fall from 38% to 23%. If the bounces' 14 ms went with that share alone, 5 ms; part of
it is the bounce ray itself and the reorder, so 3 to 5 was the guess.

**4090, 27 Dec** (meadow, 1920x1080 drawn, build 6a8d58ca4, trace in ms, two shots each in turn): 25 cm cells 12.5 and 13.0, smaller
cells 12.3 and 12.7, smaller cells read before the hit 13.0 and 12.5; walking 13.4 with the old cells, 14.3 with both. The
counters say it ran: 68% of the first bounces' hits ended before their shader, 0% inside it. So a hit that ends in the
cache inside its shader was already cheap, and `radiance_cache_before_hit` stays off.

**Not found.** A published radiance cache made for dense vegetation. Split Radiance Cascades reports leaves blurred
together; AC Shadows and RE Requiem shorten what one hit costs instead.

**What 8 ms still needs.** The camera hit: one shared lighting shader in place of a copy a material, light rays that
start no leaf shader, and the camera's hit from a visibility buffer.

Sources: ORCA, SIGGRAPH 2026 Advances; NVIDIA SHaRC 1.8.3 integration guide (read for ideas, no code taken); Binder et al.,
"Fast Path Space Filtering by Jittered Spatial Hashing", 2018; NVIDIA, "Shader Execution Reordering" whitepaper, 2022;
Split Radiance Cascades, https://arxiv.org/abs/2607.20384 ; Capcom, "Implementing Real-Time Path Tracing in RE ENGINE",
GDC 2026.
