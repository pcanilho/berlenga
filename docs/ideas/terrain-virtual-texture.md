# Terrain virtual texture

Paulo picked this as the first big optimisation (6 Dec). The ground shader (TerrainMaterial3D) costs about half the raster
frame at the S1 view (97 of 194 ms on the 4090: opaque, depth pre-pass with normal and roughness, shadows), and it runs
again at every path-traced terrain hit. A runtime virtual texture blends the layers once into cached pages around the
camera, and every pass then reads one set of pages instead of running the blend.

## Latest (2024-2026) first

Paulo's mandate (6 Dec): newest shipped titles and talks first. Checked Dec 2026.

- **Call of Duty**
  - Nothing on terrain after the 2023 super terrain talk (below). That talk is still the newest published terrain VT.
  - Olejnik, Advances 2026, "Variable Rate Ray Tracing in COD MW4"
    (https://advances.realtimerendering.com/s2026/content/SIGGRAPH2026%20-%20Micha%C5%82%20Olejnik%20-%20Variable%20Rate%20Ray%20Tracing%20in%20COD%20MW4.pdf):
    - Hit shading uses a bindless uber shader with full material parity, bucketed by material features.
    - Ray tracing runs at quarter resolution.
- **Assassin's Creed Shadows** (Anvil, 2025), Advances 2025
  (https://advances.realtimerendering.com/s2025/content/Advances%202025%20-%20Raytracing%20the%20world%20of%20Assassin's%20Creed%20Shadows.pdf):
  - Terrain for ray tracing is "loaded dynamically around player", split into patches with "its own texture atlases"
    (slide "World Space texture atlas for terrain"). Hits use simplified shading.
  - This is the closest shipped match to the design below: a world-space terrain cache around the player that rays
    read.
  - Four seasons change the materials, with no transition between them.
- **Unreal 5.5 to 5.7**
  - Runtime VT is unchanged in kind. Adaptive RVT has been there since 4.27, capped at 4096 tiles a side.
  - 5.6 frees pages sooner (r.VT.PageFreeThreshold 15). 5.7 releases unused VT spaces after 150 frames
    (https://tomlooman.com/unreal-engine-5-6-performance-highlights/,
    https://tomlooman.com/unreal-engine-5-7-performance-highlights/).
  - Open issue UE-309761 (Won't Fix, Aug 2025): landscape RVT stays blurry after camera jumps, because feedback lags
    (https://issues.unrealengine.com/issue/UE-309761). One more reason to keep residency by distance plus a resident
    coarse level.
  - The docs still don't say whether the path tracer samples RVT.
- **id Tech 8, DOOM The Dark Ages** (Sousa, Advances 2025,
  https://advances.realtimerendering.com/s2025/content/SOUSA_SIGGRAPH_2025_Final.pdf):
  - Ray tracing is used for visibility. Hits read a world radiance cache that shades about 20k entries a frame with the
    raster's code.
  - Nothing on terrain textures. The "Cut path tracer bounce cost" thread owns that idea.
- **Frostbite and Battlefield 6** (2025)
  - Nothing published on terrain rendering.
  - The newest terrain talk is GDC 2023 (Keable, procedural tools,
    https://www.ea.com/frostbite/news/procedural-terrain-in-ea-sports-pga-tour), which covers authoring, not VT.
- **GTA VI**
  - No primary technical source exists. Rockstar has published no talks; only fan sites, which don't count.
- **Papers**
  - Disney, "A Texture Streaming Pipeline for Real-Time GPU Ray Tracing", SIGGRAPH 2025 talk
    (https://blog.yiningkarlli.com/2025/08/texture-streaming-pipeline-for-real-time-gpu-ray-tracing.html):
    - Blocks streamed on demand into a capped 2 GB cache (LRU, cuckoo-hash lookup), above 95% of untextured speed.
    - Ray hits lerp the 2 nearest mips.
  - Pharr et al., I3D 2024 best paper, stochastic texture filtering
    (https://research.nvidia.com/labs/rtr/publication/pharr2024stochtex):
    - Filter after shading: one tap per sample instead of bilinear or trilinear.
    - Fits both the page reads and the per-pixel overlays.
  - NVIDIA RTX Neural Texture Compression SDK (https://github.com/NVIDIA-RTX/RTXNTC):
    - A 2K material in 2.5 MB vs 12 MB BC, and it works in hit shaders.
    - Candidate for the source layers once pages exist, to free VRAM. Inference on load to BC needs no shader change.

What changes in the design:
- Ray hits read the same pages (AC Shadows does this).
- Software trilinear uses 2 mips (Disney).
- Stochastic texture filtering is an option on the page reads.
- NTC on load for the source scans is a later VRAM step.

## Background (2008-2023)

- **Far Cry 4, adaptive virtual texture** (Ka Chen, GDC 2015,
  https://media.gdcvault.com/gdc2015/presentations/Chen_Ka_AdaptiveVirtualTexture.pdf).
  - Near terrain only: beyond 300 m the game draws baked vista geometry.
  - Target 10 texels/cm. Virtual texture 512K², indirection 2K² with 11 mips (32-bit entries), physical cache 9K² of
    256² pages plus a 4-texel border (8x anisotropic).
  - 64 m sectors each get a "virtual image" sized by distance: 64K² for the nearest, halving outward to 1K².
  - Feedback is 1/8 resolution page IDs from the G-buffer pass. Requests are sorted coarse to fine and the work is spread
    over frames. Pages are compressed to BC at runtime and procedural decals are baked in.
  - Cost on PS4: 0.1 ms GPU static, 0.5 to 1 ms while caching. 220 MB in total.
- **Battlefield 3, procedural virtual texture** (Widmark, GDC 2012,
  https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/gdc12-terrain-in-battlefield3.pdf).
  - 32 texels/m in the cache, plus detail splatted per pixel near the camera.
  - Pages are 256² with a 2-px border, stored as two DXT5 (albedo + normal X; smoothness, normal Y, specular, normal Z),
    compressed on the GPU.
  - **No GPU feedback.** Residency comes from a CPU quadtree priority (1.0 = one pixel per texel), raised where the
    ground changes and lowered when occluded.
  - Indirection is **6 clipmap layers of 64²**, recentred toroidally. A new tile cross-fades from its parent.
  - About 0.25 ms per frame to composite. Destruction re-composites tiles.
- **Call of Duty, large-scale terrain** (Etienne, Advances SIGGRAPH 2023,
  https://advances.realtimerendering.com/s2023/Etienne(ATVI)-Large%20Scale%20Terrain%20Rendering%20with%20notes%20(Advances%202023).pdf).
  - FC4's scheme scaled up: 24 mips, 10 px/cm, 64 m sectors, terrain up to 16.8 km.
  - A default sector over the whole world is always resident (16 mips). It is the fallback for anything not yet cached.
  - 256² pages with a 4-px border and 2 physical mips, stored as 2xBC3 or 3xBC1.
  - Budget 4 to 20 pages per frame. Physical cache from 13² pages (very low) to 42² (ultra).
- **Unreal runtime virtual texture**
  (https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-texturing-settings-and-properties-in-unreal-engine,
  https://dev.epicgames.com/documentation/unreal-engine/runtime-virtual-texturing-in-unreal-engine?lang=en-US).
  - Formats: BaseColor BC1, Normal BC5, roughness and specular in BC3, height 16-bit. A border of 2 or more texels.
  - GPU feedback drives residency. 8 page uploads per frame in game. The content is camera independent.
  - The docs don't say what the path tracer samples.
- **Filtering** (van Waveren, "Software virtual textures",
  http://mrelusive.com/publications/papers/Software-Virtual-Textures.pdf).
  - Anisotropic filtering stays inside a page while max anisotropy ≤ 2x the border.
  - Take derivatives from the virtual UV and sample with explicit gradients.
  - Trilinear needs either a stored extra mip or two translations blended in the shader (FC4 does the latter).
- **Ray tracing.**
  - No engine documents VT residency for ray hits. The practice is an always-resident coarse level (CoD's world sector,
    UE's streaming low mips) and ray-cone LOD at hits (Akenine-Möller et al. 2019,
    https://research.nvidia.com/publication/2019-03_Texture-Level-of; JCGT 2021,
    https://jcgt.org/published/0010/01/01/paper.pdf).

## What fits this fork

1. **Residency by distance and frustum (BF3), not GPU feedback.**
   - Godot's shading language can't write storage buffers, so the material has no way to write feedback.
   - Feedback from raster pixels never asks for what bounce rays hit. Paths hit ground behind the camera and under trees.
   - Desired texel density at distance d is the pixel footprint there: about 1250/d texels/m at 1440p with a 60° fov.
   - Inside the frustum the density follows the output resolution. Outside it, the density is quartered (bounce rays
     and shadows; Ray Reconstruction hides it).
   - Rough sum from 1 m to 16 km: about 45 M texels, so a physical cache of 32² to 40² pages of 256². That matches CoD's
     ultra tier.
2. **Clipmap indirection (BF3, Tanner 1998).**
   - One level per mip, each 64x64 entries centred on the camera and recentred toroidally, stored as a small
     RGBA8 texture array. A level covers 64 pages of its mip.
   - Level 0 is 1024 texels/m (FC4 and CoD near density). About 14 levels reach the ring's 44 km.
   - The coarsest level covers the whole world and is always resident: the fallback for rays and fast moves.
3. **Pages baked by the existing material pass.**
   - `render_material()` (the SDFGI and lightmapper MRT path: albedo, normal, ORM, emission) draws the terrain chunks
     with an orthographic camera straight down into a page's rect.
   - The bake runs TerrainMaterial3D's own code, so pages match the per-pixel look by construction. Its derivatives
     are the page's texel size, so the shader's footprint filtering (LEADR, far blend) prefilters correctly for each
     level. The far blend keys on the level's texel size instead of the camera distance.
   - 256² pages with a 4-texel border (8x anisotropic). Budget about 16 pages per frame, coarse before fine.
   - A new page fades in from its parent (BF3).
4. **What the pages hold, and what stays per pixel.**
   - Baked (view independent): albedo, roughness, specular, the perturbed world normal, ground height for the blends,
     and a material mask the overlays need (porosity, sand, mud, rock).
   - Per pixel, as overlays on the page values:
     - wetness and puddles, snow cover, sea tide, ground deformation prints;
     - the camera cut-out discard;
     - sky occlusion and sun horizon terms (time of day);
     - the canopy shade.
   - These are a few taps each against the dozens the blend takes today.
   - **Steep faces stay per pixel.** A top-down page stretches on cliffs, so texels above the cliff slope threshold keep
     today's triplanar and face path. This is the only way to keep cliffs from losing detail. It costs on mountain
     views only.
5. **Invalidation by region.**
   - Terrain edits, stand map, cover, climate and season changes mark rects dirty, and the pages under them are rebaked
     within the page budget.
   - Slow changes (month, climate) are time-sliced over all pages.
6. **Memory and compression.**
   - Three layers: albedo BC1, normal BC5 (XZ of the world normal), roughness, specular, height and mask in BC3.
     That is 2.5 bytes per texel, about 160 MB at 32² pages plus the 2-level blend's extra reads.
   - The encode reuses the betsy module's GPU BC1, BC3 and BC5 shaders.
   - VRAM is tight (23.7 of 24.5 GB in the heaviest bench), so the cache size is a setting per quality level
     (CoD: 13² to 42²). Step 1 runs uncompressed RGBA8 and step 2 adds BC.
7. **Sampling.**
   - Pick the level from the virtual-UV derivatives (ray-cone width at path-traced hits).
   - Step coarser until a resident entry is found. Software trilinear blends the two nearest levels.
   - Sample with textureGrad on the physical atlas, using the virtual derivatives scaled to the page.
   - Raster colour, the depth pre-pass's normal and roughness, and PT hits all read the same pages.

## Plan

1. Core: clipmap indirection, page atlas, CPU residency by distance and frustum, page bake through render_material,
   uncompressed. Setting `rendering/terrain/virtual_texture` (on by default once it matches), plus per-quality cache
   pages.
2. TerrainMaterial3D virtual-texture mode: sample pages, overlays per pixel, steep faces per pixel, PT hit path.
3. BC compression on the GPU (betsy).
4. Region invalidation from the ground systems' change events.
5. Cloud checks: lavapipe raster and PT stills against today's per-pixel shader at 100% crop, plus the page bake count
   per frame. PC: the S1 ground A/B and the realtime runs through tools/perf_gate.py.

## Results

Built on branch claude/project-thread-0w9aor (620a0fb8, cadd9189), 6 Dec.

- **Engine.** `RenderingServer::scenario_bake_material` draws one material's instances in a region through an
  orthographic camera (render_material's bake pass). Material shaders get `IN_BAKE_PASS` and `BAKE_OUTPUT0..3`
  (four attachments, formats of our choosing) and `IN_DEPTH_ONLY_PASS` (shadow and plain depth passes, so the
  colour work can be skipped there). Godot's shader preprocessor resolves `#if` itself, so `MODE_*` defines never
  reach material code; the bake pass is a flag in the scene data on the material variant.
- **What the pages hold.** The blend through rock detail ("head"): albedo's square root and roughness (BC3); the
  normal's x and z (BC5); porosity and a baked flag; the rock, scree, sand and bare shares; the gully floor and the
  moraine's stones over the turf (BC5 pairs). 6 bytes a texel, 240 MB at 24 x 24 pages (raw RGBA8: 640 MB).
  Compressed on the GPU as each page bakes with betsy's BC1 and BC4 shaders, stitched into BC3 and BC5.
- **Per pixel still.** Everything after the head (grains, grass tint, far blend, deformation, stands, frost,
  contact, far stones, wetness, snow, canopy, sky occlusion, glitter). Faces past `max_slope` (50 degrees), cliff
  and bank relief, near scree parallax, moraine stones and opened ground take the whole blend per pixel.
- **Sampling.** The level from the ray-cone ellipse (anisotropy up to the project's level, capped by the 4-texel
  border); both levels around the footprint always read (one copy of the reads: the hit shader with two copies took
  10 minutes to compile on software Vulkan); the page's v runs toward -z (found with a bake that wrote its world
  position). The indirection is one 2D texture because the path tracer's bindless textures are 2D only.
- **Invalidation.** Ground touch-ups rebake the pages under them (margin: the relief's reach plus 8 m); a rebuild or
  any change to the ground material rebakes all, the coarsest level first, with the blend per pixel until it is
  back.

Checks on software Vulkan, river valley template step 1, 960 x 540, raster:
- Setting off: pixel-identical to main (the page reads are left out of the shader at code generation). First-frame
  compile 3.7 min, as main.
- On vs per-pixel: mean difference 0.89/255, p99 4.7, at texel level. The pages read slightly sharper near the
  camera: hardware anisotropic filtering along the view, where the per-pixel blend prefilters by the footprint's
  long axis.
- Compressed vs raw pages: 0.32/255 mean, p99 1.7.
- 319 pages resident over 11 levels for that view.

PC jobs: /mnt/project-files/fork/pc-jobs/next-batch-terrain-vt.md (S1 raster and PT, on, off, raw).

Global changes (the material's layers, scans, season) mark every page stale: the old page is read until it is
rebaked within the budget, after the missing pages, coarse levels first, so the frame never falls back to the
per-pixel blend everywhere at once. Ground edits and rebuilds drop the pages under them at once (exact).

## Follow-ups (cloud research, 6 Dec)

### Cache size by quality

The sizes and memory in use since 23 Dec: "Cache size, footprint and refused reads" below (8-texel borders, a second
mip and two more atlases since this table). Memory at 6 bytes a texel (BC3 + 5 x BC5), 264-texel slots:

| Pages a side | Slots | VRAM | Note |
|---|---|---|---|
| 13 | 169 | 71 MB | CoD's very low tier |
| 18 | 324 | 135 MB | |
| 24 | 576 | 241 MB | default |
| 32 | 1024 | 428 MB | |
| 42 | 1764 | 738 MB | CoD's ultra tier |

- The river valley view at 960 x 540 wanted 319 pages over 11 levels. Each level's distance band and its page
  both double per octave, so the count per level stays near 30 whatever the level; a higher resolution shifts the
  bands toward finer levels more than it adds pages.
- A full atlas does not blur: pixels whose page finds no slot run the blend per pixel, at its full cost.
- Proposal for the quality ladder: Low 13, Medium 18, High 24, Ultra 32. The PC runs should log the resident count
  at S1 and in the bamboo view before the ladder is fixed (Low may sit below a view's need: blurrier, not wrong).

### Steep faces (S1 coverage, 6 Dec evening)

Primary source for the shipped alternative: Jiao, "Performant High-Quality Terrain and Biome in Delta Force",
GDC 2025 (https://media.gdcvault.com/gdc2025/Slides/Jiao_Hang_Delta+Force+Performant.pdf).

The debug view (`rendering/terrain/virtual_texture/debug_view`: Reasons or Slope) on the landscape bench's S1
view, lavapipe 960 x 540, trimmed loads:

| Share of the frame | |
|---|---|
| Read from pages | 4.7% |
| Faces past max_slope (50) | 52% (near wall mostly 70-80, ridges behind 50-70, about 15% past 80) |
| Cliff or bank relief | 2.6% |
| Sky, water, waterfall | the rest |

S1 is a canyon: almost all of its ground keeps the blend per pixel, so the pages cut little of its cost as built.

Why top-down pages cannot simply take steeper faces: a slope's footprint in plan is shorter down the fall line by
cos(slope), so the shader picks a level log2(1 / cos) finer (within the anisotropy) and a steep page is wanted
1 / cos farther out, (1 / cos)^2 the pages. Measured with residency by slope (below):

| max_slope | Pages wanted at S1 | Atlas (24 x 24) |
|---|---|---|
| 50 | 1006 | 576 |
| 80 | 4321 | 576 |

At 80 the full atlas sent the far ridges to coarser pages: their erosion detail went visibly soft. Delta Force
(GDC 2025, Jiao, "Performant High-Quality Terrain and Biome") bakes triplanar into its runtime VT the same way and
accepts the lower close-up resolution on cliffs; this fork does not accept that loss.

Built (branch, 6 Dec):
- Each chunk measures its steepest step per 16 m sub-cell (`Chunk::steep`, 4 x 4 a chunk, as an angle byte);
  the virtual texture keeps a max pyramid of them and wants a page out to 1 / cos(its steepest face) farther,
  never past max_slope or the anisotropy.
- Guard in the shader: a pixel whose own level is not resident (still baking, or more pages wanted than the atlas
  holds) keeps the blend per pixel instead of a coarser page; the trilinear partner is only the next level. This also
  fixed a latent softening on 40-50 degree slopes, which read the level above their footprint when the finer level
  was not wanted.
- `get_wanted_count()` reports the pages the view wanted.

With the guard, S1 at 50 degrees read only 0.3% of its frame from pages (8.8% wanted a page that the full atlas
could not hold): its earlier 4.7% had been coarser pages, softer than the blend.

#### Side pages (built 6 Dec night, branch)

Faces that look more along x or z than up (the shader's dominant triplanar axis, as its biplanar blend picks) read
pages in that axis's plane. Their count follows the faces' true area: in the side plane a face is foreshortened by
1 / sqrt 3 at worst, the same bound a page from above now has (it serves only faces that look most up).

- Measure: each chunk's 16 m sub-cells record which ways their steep steps look (past 40 degrees: +x, -x, +z, -z)
  and their height range (`Landscape3D::SteepCells`); the virtual texture keeps an OR / min / max pyramid of them.
  Pages finer than a sub-cell ask Landscape3D for the grid points under them (`_vt_fine_range`).
- Residency: per level, the plan's cells of the level's page size within its band (sqrt 3 farther, as above); a cell
  with steep faces wants, per side it has, the pages over its height range. Key: level, side, lateral index, height
  index, slab index (along the side's axis).
- Lookup: no clipmap (the faces are sparse): a 64 x 64 RGBA32F hash table (lateral, height, slab, slot + 4096 x
  (level x 4 + side)), 8 linear probes, the same integer hash on the CPU and in the shader.
- Bake: an orthographic camera on the slab's outer face looking against the side's normal, right = up x normal, so
  the first face it meets is one that looks its way (back faces culled). The bake writes that face's depth over the
  slot's width (layer 3.b, a seventh atlas: BC5 of layer 3's .ba).
- Read: a pixel compares its own depth in the slab with the page's: off by more than 4 texels (another face of the
  slab, or a ridge in front of it) it keeps the blend per pixel; the coarser level of the pair is dropped the same
  way.
- Priority: pages by the pixels they serve (distance x pixel angle over the level's texel), not coarse levels first;
  with the atlas full, a missing page evicts the wanted page worth the fewest pixels when it is clearly worth more.
- Settings: `side_pages` (on), `max_slope` (90: every face; without side pages at most 50).

Fixes after the first S1 run (7 Dec, 341d8e0d): the BC4 compressor read .w for channel 2 (depth, porosity and sand
pages were wrong); with the atlas full the bake loop stopped, so stale resident pages never rebaked (the coarse
streaming ground stayed in them); pages rebake where a chunk's or tile's mesh changes by more than half their texel
(`invalidate_geometry`); the material bake pass is double-sided, so a side bake discards faces that do not pick its
side. Verified by a position-coded bake: texel u is the camera's right, row 0 the slab's bottom.

S1 result (cloud, 960x540, both sides `--min-settle=450`): nearly every cliff pixel reads a side page (debug view 3);
VT on vs off: bias 0.3/255, high-pass detail wall 1.03, far ridges 0.99, valley 0.99. S1 wants about 1556 pages
against the 576 slots. An earlier A/B without `--min-settle` showed +2/255 and 8% softer ridges: the VT side settled
the ground cover in about 150 frames and the off side in about 400, and the scene kept changing meanwhile (waterfall
mist, volumetrics). A/B stills need the same frame count on both sides.

### Page borders, anisotropy and the atlas mip (PC tier 2, 7 Dec)

The PC's first S1 A/B (c2ccaeb7, 4090) showed thin dark seams on the canyon wall with VT on (28 dB worst tile in
realtime) and the opaque pass 4-6% slower than per pixel. The seams: the hardware's anisotropic filter reaching past
a page's border into the next slot's page in the atlas. The cloud's CPU device filters isotropically, so it never
showed there.

What shipped systems do (newest first):
- Call of Duty terrain (Etienne, SIGGRAPH Advances 2023, "Large Scale Terrain Rendering"): physical pages with
  4-texel borders, "required for 8X anisotropic filtering"; the physical textures have 2 mips.
- Unreal Engine 5 (Virtual Texturing settings docs): "Larger borders enable a higher degree of anisotropic
  filtering"; runtime VT border 2 fixes bilinear seams, more is needed for anisotropic sampling. r.VT.MaxAnisotropy
  defaults to 8.
- Far Cry 4 (Chen, GDC 2015): 256 pages with 4-texel borders (264 viewport), 8x anisotropic.
- id Tech 5 (van Waveren, "Software Virtual Textures", 2012): the footprint stays in one page "when the maximum
  anisotropy is less-equal to twice the border width"; trilinear filtering by one extra mip in the physical texture
  (25% more memory); a 4-texel border for anisotropy up to 8.
- Sparse (reserved) resources, where the hardware's page table filters across tiles with no borders
  (PLAYERUNKNOWN Productions' VT): not usable here, the side pages are keyed by a hash, not a virtual 2D texture.

Why the rule broke here: it assumes the hardware picks the mip so the footprint's short axis is at most a texel.
This atlas had one mip and blended two page levels in the shader, with the finer level the floor of the footprint's
log2: its short axis is 1 to 2 texels there, so the long axis reaches twice the anisotropy (16 texels at 8x) and
half of it each way crosses a 4-texel border. The pixels past 8:1 were also filtered by the sampler at 16x.

The fix, as the shipped systems: 8-texel borders (272 slots, +6%) and a second mip in each atlas (the slot's 2x2 box
average, compressed as the first), sampled once with the hardware's trilinear filter: the long axis then stays
within 8 texels at the 8x cap (4 at the mip, inside its 4-texel border). Pixels more anisotropic than 8:1 keep the
blend per pixel, which filters them at the full 16x (no blur across the short axis). One read per layer instead of
two (the coarser level's page is no longer read), and a level serves only footprints of 1 to 2 texels, so fewer pages
are wanted.

Cloud check (S1, 960, lavapipe, 59386137): opaque pass 38% cheaper with VT on than off (CPU device, indicative
only; a 4x cache changed it by under 1%); the debug view shows most of the wall reading pages and the grazing strip
past 8:1 per pixel. The dark lines in the PC's worst tile are the rock's own cracks: VT off rendered at 1920 and
box-filtered to 960 (a 2x supersampled reference) shows them in the same places, and against that reference VT on
scores 33.3 dB on the wall and the per-pixel blend 30.1 dB (whole frame 33.2 vs 31.2). The per-pixel path fades them
on grazing walls (its footprint's long axis); the pages keep them as the reference does.

### GPU page feedback (8 Dec)

Snag: S1 wants 1529 pages at 960 x 540 (1188 side pages, 341 from above, 184 out of view; TERRAIN_VT_STATS) against
576 slots. The distance rule asks for every page whose footprint band meets its distance range, with no occlusion:
every steep face of a cell (each side, over its whole height range) counts, hidden or not.

Research (latest first): Call of Duty's terrain (Etienne, Advances 2023) writes one 32-bit request per pixel of a
240 x 136 feedback buffer in the opaque pass (desired mip, sector, quad-tree node), unsynchronised, read back 3 frames
later; the CPU counts unique requests, sorts by popularity, rescues pages already visible, requests at most a third of
the cache at once and recycles pages unrequested for 3 frames. Its ultra cache is 42 x 42 pages. Unreal's runtime and
streaming virtual textures run the same loop (feedback buffer at a fraction of the screen, Feedback Resolution Factor;
lower factors cost more and cut latency). id Tech 5 (van Waveren 2009, 2012) started it. A search for newer shipped
schemes (2024-2026) found none that replace it. Battlefield 3's distance-only residency (ours so far) predates it.

Built (behind rendering/terrain/virtual_texture/feedback, per frame, off until the cloud and PC A/Bs pass):
- A spatial fragment output PAGE_FEEDBACK (uvec2): Forward+'s colour pass stores it for one pixel of each 8 x 8 cell,
  a different one each frame (frame_number x 37 mod 64), into a storage buffer (set 1, binding 47; 480 x 270 cells
  cover 3840 x 2160, 1 MB). Depth, bake, Compatibility and path-traced variants drop it (Mobile: "Pages on phones").
- PageFeedbackRD (servers/rendering/renderer_rd): 3 buffers, the one written last frame read back with
  buffer_get_data_async, a cleared one bound for the next; requests = the non-zero cells.
- The ground shader writes the 64-bit key of the page it wanted (level + 1 in the top bits), resident or not.
- TerrainVirtualTexture keeps each asked-for page 90 frames past its last readback (one pixel in 64 a frame), ranks
  them by a decayed count of the cells that asked, and wants them first. The distance rule stays: out of view for
  path-traced bounces and shadows, and in view as a prefetch that only takes slots left over (its priority sits far
  above the eviction margin, so it never evicts an asked-for page). No terrain requests for 90 frames (a path-traced
  view without a colour pass, no ground in view): the distance rule alone, as before.

Gotchas found building it: the swap runs at the start of the renderer's scene render (both the plain and the path
tracer's entry points; a consumer's call_on_render_thread never reached it), and the path-tracing renderer replaces
the plain one at start-up, so the old one's teardown must not clear the newer singleton. The landscape bench's settle
frames are undrawn (disable_3d), so requests start with the first drawn frame. First S1 readbacks: ~7,900 requests a
frame (of 8,100 cells at 960 x 540) naming ~200 distinct pages, against 1,529 pages by distance.

### Page requests from the path tracer's camera rays (23 Dec)

Snag: the 4090's path-traced valley (S1 at 1920 x 1080) spends 81 of its 110 ms in the trace, against 33 in the
meadow. The path tracer draws no colour pass, so PAGE_FEEDBACK was dropped there and the cache filled by the distance
rule alone: about 5,700 side and 1,250 top pages wanted, 1,370 of them out of view, for 576 slots. A camera hit whose
page is not resident runs the whole layer blend, the largest hit shader in the scene (above: 25.1 k spilled VGPRs in
the primary group). Raster in the same view, 4090: opaque 84 to 93 ms with requests, 107 to 111 without, 113 with
reads off, so without requests the pages do next to nothing there.

Research (latest first):
- SIGGRAPH 2026 (Advances course list): nothing on terrain or virtual textures under path tracing. Its two talks on
  tracing cost are ORCA (EA SEED, in the fork already) and variable rate ray tracing (Call of Duty: Modern Warfare 4:
  a ray budget per pixel, below one sample where history holds), a lever for the ray count, not for the hit.
- GDC 2026, RE Engine: the primary surface comes from the G-buffer, so its material cost is raster's.
- Assassin's Creed Shadows (Advances 2025): terrain hits read an atlas filled in patches round the camera, by
  proximity: right for its bounce hits, which see all round. Our bounces do the same with the coarser pages.
- Indiana Jones (NVIDIA 2025): the gain was live state held across the trace (222 to 84 bytes, 15%).
- Call of Duty's terrain (Advances 2023, above): requests from what the view shows, sorted by how many asked.
No newer shipped path tracer that documents page requests from rays was found. The request itself is the usual one;
what is ours is that the camera's hit writes it, since here that hit is the primary surface.

Built, on wherever rendering/terrain/virtual_texture/feedback is (its default):
- The camera ray's closest hit stores PAGE_FEEDBACK into the buffer the raster colour pass writes (PageFeedbackRD,
  set 0 binding 63 of the path tracer): one pixel of each 8 x 8 cell, a different one each frame, first sample only.
  Same key, same readback, so TerrainVirtualTexture needs no change.
- Bounces ask for nothing: they read whatever page is resident. The store folds out of the bounce hit groups, and
  materials that do not write PAGE_FEEDBACK compile none of it. No any-hit shader or shadow ray writes, so no ray
  loses its early exit, and the store runs after the reorder, inside the hit.
- The distance rule stays for what is out of view, as in raster.

### Cache size, footprint and refused reads (23 Dec)

Snag: the 4090's raster valley (2560 x 1440 output, DLSS at 0.75) drew its ground in 51 ms of a 77 ms frame. The cache
was meant to replace the layer blend there, and for much of the picture it did not.

Research (latest first): SIGGRAPH Advances 2024 to 2026 and GDC 2025 and 2026 hold no new scheme for the residency of a
runtime virtual texture. In use: Call of Duty's terrain (Etienne, Advances 2023: requests sorted by how many pixels
asked, a page's asks added to its parents', 13 to 42 pages a side by quality), Unreal's virtual textures (the view's
mip bias is part of the requested level) and, for grazing footprints, footprint assembly (Schilling, Knittel and Strasser
1996; McCormack et al. 1999: several reads along the footprint's long axis).

What was wrong, and what is there now:

- Footprint under an upscaler. The shader took the drawn pixel's footprint and the distance rule the output pixel's, so
  at 0.75 about 41% of the pixels named another level than the one baked for them. Both now use the output pixel's,
  the density the layer scans are already sampled at (the upscaler's mip bias).
- Size. Asked for at 1920 x 1080 with room for all: 563 pages; half the asking pixels are served by 42 of them, 90% by
  184, 99% by 366. 576 slots were full of these, the coarsest level and what had just left the view, and kept baking
  under a still camera (1.3 ms a frame on the 4090). A 1440p output should ask for up to 1.8 times as many (the ratio
  of the pixel counts; not measured).

| Quality | Pages a side | Slots | Memory |
|---|---|---|---|
| Low | 16 | 256 | 190 MB |
| Medium | 22 | 484 | 360 MB |
| High (default) | 30 | 900 | 670 MB |
| Ultra | 36 | 1296 | 960 MB |

- Refused reads: 17% of the picture had its page held and ran the blend anyway.
  - 8.4%: footprints more than 8:1 anisotropic, past what a page's 8-texel border holds. Up to 5 reads along the long
    axis now, each within 8:1; the level still follows the short axis.
  - 6.2%: a filtered read that touched texels not baked (the edge of a side page's faces). Those texels are zero, so
    the read is divided by its baked share, as with premultiplied alpha; under half baked it is still refused. Side
    bakes also draw a band of faces past the 45 degree switch, so the border between two sides is held by both.
  - 2.7%: another face's depth. It was compared after a filter over texels not baked; it is divided by the same share.
- Relief (`relief_displacement` with tessellation) reads one or more levels above the pixel's page. The pages over an
  asked-for page are wanted with its asks added; out of view, where the dicing is up to 5 times wider, the two levels
  over each page as well.
- Reflections. The path tracer's camera hits ask for pages, but ground seen in a mirror or through water asked for
  nothing and read the coarsest level. A specular path's hit now asks where its pixel's cell is still empty, so ground
  seen directly keeps the first claim. Diffuse bounces still ask for nothing: their footprint is as wide as the bounce is
  long, mostly past the coarsest level's texel.

Picture (landscape_edits, `--uplift=4 --up=0.5 --back=8`, 640 x 360, ground only) against the blend drawn at 1920 x 1080 and
box filtered (9 samples a pixel): pages 34.2 dB, pages with the old refusals 34.1 dB, the blend per pixel 33.3 dB.

The bench prints the hit rate: `PAGE_CACHE hit=... asked=... held=... size=...` (`get_feedback_held_share()`);
`debug_view` = Side tints every pixel by why it reads no page.

### Ledge shadows in the pages (23 Dec)

Snag: on the 4090 the valley's opaque pass stayed at 50 ms with nearly every pixel reading its page (68 ms with none).
What such a pixel still paid, measured in landscape_edits (steep view, 640 x 360, lavapipe, the frame's GPU time): 264 ms;
159 without `cliff_self_shadow`; 148 without the other overlays as well; 134 with a plain StandardMaterial3D. The ledge
shadow marched the relief's noise toward the sun in up to 12 steps for each cliff pixel, page or no page.

Research (latest first): Fourier-compressed horizon maps (Fast Planetary Shadows, HPG 2025) keep every direction's
horizon in 16 coefficients, and at 16-bit floats; for one sun a single value does. Horizon mapping (Max 1988; Sloan and
Cohen 2000), which the far sun shadows (docs/ideas/terrain-material.md) already use for the hills. Call of Duty's terrain
(Advances 2023) shades from the virtual texture's samples alone.

Built: the page bake marches once (40 steps, no jitter) and keeps the steepest angle over the face's plane at which the
relief hides the sky toward the sun (layer 3's alpha). A pixel compares the sun's angle over its face with it, over the
sun's disc. It takes the channel that said "the normal looks down": normals are now kept in the page's own axes (from
above x and z, a side page lateral and height), where the component toward the page's camera is never negative. That
sign, filtered across a ledge's lip, had drawn single black pixels (454 to 105 in the view below,
640 x 360). The pages take no more memory. Pixels that run the blend still march.

The sun moves: the bake's sun is `terrain_vt_sun` (`RenderingMethod::scenario_get_sun_direction`, the light
`sun_direction()` gives the shader). Once it has turned half a degree the pages with ground over 35 degrees bake again
within the bake budget, read as they were until then; the next step waits for the round, so under a fast day all pages
lag by a round at most and none starves. The sun's height over the face is compared as it is now, only its bearing along
the face lags. A still sun costs nothing.

Result, the same view: 264 to 163 ms.

### A second shader for ground whose pages serve it (23 Dec)

Ask: with nearly every pixel reading a page, what does such a pixel still execute, and what is the smallest shader for it?
It ran the full ground shader and branched round the blend. A branch not taken still costs its registers (they are set for
the whole shader, so fewer pixels run at once) and its code.

Research (latest first): Unreal 5.4's compute materials bin visible pixels by shader and shade each bin alone; Uncharted 4
(Advances 2016) classifies screen tiles and gives each the smallest shader that does; Call of Duty's terrain (Advances
2023) shades from the pages alone, a missing one read coarser, with the page wanted reported per pixel. The ground here is
drawn forward, so the bin is the draw: a chunk, tile or batch of Landscape3D.

Built: `TerrainMaterial3D.get_page_material` is the same material compiled without the blend. A pixel's reads are the full
shader's; where that one would run the blend it reads a coarser page. Both shaders report through the page feedback, every
other frame, whether the pixel's page served it (`tm_vt_report`: a 16 m cell, and why not). Landscape3D draws a tile with
the page shader after 16 frames of reports without a need, and goes back at the first one: for 16 frames after a page that
was not held yet, for 120 after what no page holds (scree in parallax, moraine stones, prints). So ground coming into view
starts on the full shader. Only the colour pass changes shader (`RenderingServer.instance_geometry_set_color_material`):
the page bakes, depth, shadows and the path tracer keep the ground's own material, and a tile waits on the full shader
until the page shader's pipelines are compiled. (As a material override, the first try, a tile dropped out of the bakes.)
Rejected: drawing the full shader over the page shader where needed (two draws of the ground, and its registers for a
test); a stencil mark for it (a stencil written after a discard gives up the early depth test). The mark came back the same
day as a draw of its own ("Two shaders on one tile, split by pixel", below).

Settings: `rendering/terrain/virtual_texture/page_shader` (on); `raster_pages_only_test` puts all ground in view on it, the
most it can save. `get_stats()["page_shader_draws"]` counts the draws on it.

Timed on lavapipe, on and off by turns in one launch (`landscape_edits --ab=terrain/virtual_texture/page_shader`): 156 to 168 ms on (without its
first turn, 193 ms), 157 to 160 ms off: no gain there. The "272 to 171 ms" in the commit that added it came from two
launches sharing the CPU. The page shader is for the 4090's "No Instructions" stall ("The ground shader's size", below),
which a software renderer does not have: shots 7 to 9 of the PC job decide.

### Effects compiled out of the draws they cannot reach (23 Dec)

Ask: where does the ground's time per pixel go now that the pages are read, and what is the biggest fix?

Shader sizes with RADV (navi31, offline; `tools/rt_shader_stats` with vert and frag), the valley's material:

| Shader | Instructions | VGPRs |
| --- | --- | --- |
| Ground, with the blend per pixel | 226,807 | 252 (and 1,860 spilled SGPRs) |
| Page shader | 45,007 | 144 |
| Page shader without mud, prints and water | 35,495 | 144 |
| Page shader without snow | 39,961 | 120 |
| Page shader without sand, gravel, cover, trails, frost and canopy | 36,873 | 144 |
| Page shader without grass tint and weather | 31,811 | 144 |
| Page shader without any of them | 8,573 | 108 |
| A plain material | 6,462 | 108 |

So four fifths of the page shader are effects laid over the ground after the page is read, each behind its own test for
"is there any here".

Research (latest first): Doom: The Dark Ages (Microsoft, April 2026) shades its opaque world from a visibility buffer with
deferred texturing and variable rate compute, 1 to 2 ms at 60 Hz saved by the latter; Call of Duty's terrain (Advances
2023) reads one virtual texture and little else per pixel; Horizon Forbidden West resolves a visibility buffer per material
in compute; Uncharted 4 (Advances 2016) gives each screen tile the smallest shader that does. None gives a terrain time at
1440p, and the SIGGRAPH 2026 Advances course has no terrain talk. What they share: a pixel runs only the code it needs.
NVIDIA's note on instruction cache misses says why it matters here (the 4090's top stall in the ground shader).

Built: region gates. `RenderingServer.shader_set_region_gate` names the global shader parameters that say where an effect
lives (up to eight gates a shader); the shader guards the effect with `REGION_REACH0` to `REGION_REACH7`. For each opaque
draw of the camera the renderer tests the instance's box against those rects, and a gate none reaches is a
specialization constant of the draw's pipeline, as the camera cut-out's already was: the driver drops the code. Until such
a pipeline is compiled the draw uses the ubershader, which tests the same bits, so nothing pops. TerrainMaterial3D joins
each gate to the effect's own test, so a closed gate takes the branch the effect has for "none here". Fragment stage only:
the vertex stage must place vertices exactly as the depth prepass did. The page shader also drops the ruts, prints and mud
of the patch round a character, which it is never drawn on.
Setting: `rendering/shading/region_gates` (on). Diagnostic: `rendering/terrain/virtual_texture/raster_flat_test` draws the
ground in view plain grey, for what its geometry and lighting cost without its shader.

Which part of that shader takes the time: `rendering/terrain/virtual_texture/raster_leave_out_test` leaves parts out of its
code, one bit each: 1 snow, 2 prints, mud and water, 4 rain and wetness, 8 grass tint, 16 crops, litter and far plants, 32
trails, frost and the soil at stones' feet, 64 sea spray, 128 far cover and canopy (these eight are the region gates), 256 scree
stones in parallax, 512 the relief's normal and its ledges' shadow, 1024 sand glitter, 2048 the hills' far shadow and the sky they
hide, 4096 the ground detail's grains past their reach. 8191 leaves the page reads and the light. It is read every frame, and the
picture lacks what is left out: compare the GPU time of "Render Opaque Pass" only. The shader is built again at each change, so
draw a frame or two before the timed ones. On the valley's floor (RTX 4090, 28 Dec 2026, 1920 x 1080) the ground's pixels are 9 of
the pass's 13.1 ms, the plants 2.3 and the rest 1.8; with no plant in front the ground takes 15.4.
Timed there with no plant in front (28 Dec, the pass 17.0 ms): the scree's stones 11.3, the ledges 1.6, the grass tint 1.3, each
other part under 0.6. Compare `GROUND_PIXELS reports=` between the shots first: a part that moved a vertex off the depth pass's
place would take its pixels out of the frame, and their time with them.

### Two shaders on one tile, split by pixel (23 Dec)

Ask: why does the page shader hardly run in the valley on the 4090?

The log of the first run with it (23 Dec, 1920x1080 drawn, 2560x1440 out): the view asks for 1,181 pages, the pool holds
900, 99.7% of the asking cells read a held page, and 8 draws had the page shader. The rule was per tile: one pixel in need
of the blend sends the whole tile back. With more pages asked for than the pool holds, nearly every tile has one.

Options:

| | Picture | Cost |
| --- | --- | --- |
| A pool that holds all (1,296 slots or more) | same | about 300 MB more, and still per tile: scree, prints, another face's depth keep their tiles |
| Coarser pages for the pixels without one | softer there | none |
| Split by pixel | same | a depth-only draw of the tile |

Research: Nanite's compute materials put pixels into bins by shader before any is shaded, so a cheap variant takes the
pixels it can serve and not whole clusters ("Nanite GPU Driven Materials", GDC 2024); Uncharted 4 (Advances 2016) classifies
screen tiles and shades each with the smallest shader that serves it. Forward+ here draws the ground, so the bins are the
stencil's.

Built: `RenderingServer.instance_geometry_set_color_material` takes a pick material. The colour pass draws such surfaces
after the others, in three rounds: the pick material, depth only, marks the pixels it does not discard; the page shader
draws the marked ones; the full shader the rest. TerrainMaterial3D's pick shader makes the page lookup's decision as the
other two make it. Tiles all of whose pixels report a page still take the page shader alone, without the pick.
The pick is a draw of its own because of the depth test: the page shader asks for pages through a buffer write, and a
shader that writes and discards cannot have its depth test run first, so hidden ground would be shaded too.
A view with a material that uses the stencil, or without the depth prepass, draws all of such a tile with the full shader.
Setting: `rendering/terrain/virtual_texture/page_shader_split` (on).

### What the split's last pixels cost (24 Dec)

Ask: the valley's usual view spends 15.0 ms on the opaque pass, 5.5 with every pixel on the page shader (4090, 24 Dec, 1920 x
1080 drawn). What do the other 9 ms buy?

- About 1% of the pixels need the full shader, and in the still they do: small patches where a page holds another surface.
- 2,837 of 2,845 ground draws are split, but the split itself is cheap: the pick shader is 1,017 instructions and 60
  registers on RADV (navi31, `terrain_shader_smoke`'s material), the page shader 16,124 and 120, the full one 136,447
  and 252 with 1,755 spills. The prepass, the same geometry once more, takes 0.33 ms.
- A cache of 40 pages a side served 0.3% more of the pixels and saved 1.6 ms: about 0.5 ms for each 0.1% of the screen.

So the lever is fewer such pixels. Most of them (0.6 to 0.7%) reported another face's depth. In the side debug view
(`landscape_edits --uplift=4 --up=0.5 --back=8`) these were two things:

- Faces behind a ledge or a ridge of the same slab, which a side's page can't hold. They now read the page from above
  where its height says it holds them. Ground is a height over the plan, so only what lies under an overhang is hidden
  from there. Choosing the view that sees a face by a depth test is projective texturing's (Debevec et al. 1998); no newer
  terrain talk found on it.
- Whole contour lines on slopes read from above. The height was stored wrapped, and where it jumps from 1 to 0 the filter
  gives values between that match nothing. It is folded back and forth now.

| The view above, 640 x 360, lavapipe | Pixels with another face's depth | Pixels off by more than 8 of 255 |
| --- | --- | --- |
| Before | 330 | |
| Hidden faces read the page from above | 187 | 29 |
| And the height folded | 16 | 160 |

The largest of those changes are single black pixels of the blend that are gone. Not timed on a graphics card yet: by the
figure above the valley's 0.6 to 0.7% would be worth about 3 ms, if they are of these two kinds there too.

### Flat and smeared patches on near rock (27 Dec)

Seen in the valley with the camera a few metres from a cliff: patches with curved, sharp edges, one flat colour path traced and
long smears in raster. There the pixel's side page was held but empty, so it read the page from above, whose texels stretch down a
steep face; path traced only a coarse one was held, one colour across the patch.

Why empty: a page of the finest level is a slab 25 cm deep. The patch round a character follows the cliff relief every few
centimetres, while the pages are baked from the landscape's mesh, whose vertices are a metre apart and whose relief moves up to
80 cm. Where the two lie in different slabs, the pixel's own slab holds nothing. With the patch left out every such pixel was gone.

Built: a side page's bake also takes what lies up to a grid cell and the relief's height outside its slab, on both sides, and shows
it only where the slab itself is empty, the nearest first. One draw does it: the camera's near plane goes behind it, and the bake
pass turns the depth of what is in front of the slab round (`bake_margin_depth()` in `scene_data_inc.glsl`). That depth is never
nearer than the surface's own (`depth_less`), so hidden fragments are still thrown away before they are shaded. The pixel then
reads a page of another depth, as `always_pages` already does: its colour, with the relief's own normal.

Left out: asking for the neighbouring slab's page. It costs a second page and a search in every such pixel, and nobody asks for
that page until the empty one has been read.

### Do the pages look right in the valley? (23 Dec)

With the cache covering the view the valley's far cliffs changed: dark ledge lines and thin green bands where the blend
per pixel drew smooth rock. Rendered at 384 x 216 with each, and at four times the size without pages as the exact
picture (lavapipe, sRGB levels of 255):

| Against 16 samples a pixel | RMSE | Mean light | Contrast within 4 pixels | Correlation within 4 pixels |
| --- | --- | --- | --- | --- |
| Pages | 5.4 | 94% | 76% | 0.82 |
| Blend per pixel | 7.1 | 89% | 69% | 0.75 |

The ledges and the green are in the exact picture: the blend loses them at that distance (one sample a pixel of layers
faded by their own footprint), the pages average them. Both are still softer than the exact picture. One spot so far.

### The next coarser page where one is missing (24 Dec)

Ask: the pixels whose own page is not in the cache run the full shader, 257 ns each on the 4090, and the valley asks for
more pages than the cache holds. Can they read a page that is there?

Research: every shipped virtual texture reads the nearest coarser tile there is while the right one is on its way (van
Waveren, "Software Virtual Textures", 2012; Unreal's runtime virtual textures), and Call of Duty's terrain (Etienne,
Advances 2023) adds a page's asks to its parents'. No talk or paper of 2024 to 2026 was found that replaces either. This
cache had the opposite rule, the exact blend and never a coarser page, from when a coarser page meant any level, so any blur.

Built (`rendering/terrain/virtual_texture/next_coarser`, on): one level coarser and no further. That is the second level
trilinear filtering mixes in anyway, so its texels are half as fine at most. Where that page is missing too, the blend. For it to be there:

- A page not held adds its asks to the coarser page's. That one serves up to four of them, so it ranks first.
- In a full cache a page gets in once the pixels it missed have cost its bake (below). A pixel left to the full shader
  counts as 15 texels of a bake here (257 ns against 17.6).
- When the page itself is in, the coarser one is no longer asked for, and its place is the first to go.

`landscape_edits`, 960 x 540, lavapipe, a cache too small on purpose. "On" and "off" are the share of the pixels left to
the full shader:

| View | Pages asked for, held | Off | On |
| --- | --- | --- | --- |
| Crater, still | 58, 36 | 24% | 0% |
| Crater, still | 58, 25 | 38% | 23% |
| Crater, 16 m forward in 40 frames | 58, 36 | 45% | 11% |
| Cliff from the side, still | 139, 81 | 12% | 7% |

The picture (`--vt-truth`: against the blend at 4 x 4 the pixels), first row: the 2% of the pixels that change are 26.6 dB
from the exact picture, with the blend 26.7, and as sharp (mean step between neighbours 16.0 and 15.4; exact 22.0). The
whole picture is 38.8 dB against 38.9. In single patches the pages differ from the blend by more, up to 10% in
brightness, but by as much with every page in: that is the page, not its level. Nothing traded places in 60 frames of a trembling view.

The cliff: 18.7 dB on the changed pixels both ways. What is left there reads mostly side pages, whose slab a
level up is twice as deep and holds another face of the ledges, and reads along a long footprint that cross into a page
nobody asked for.

Not timed on a graphics card yet.

### Pages trading places in a full pool (23 Dec)

Seen on the 4090 with a still camera and 1,181 to 1,523 pages asked for 900 slots: 0 to 2 pages baked every frame, for as
long as the run lasts. A page's worth is its count of asking cells, one pixel in 64 a readback, faded by 0.75 each time:
an average over four readbacks. A page few cells see swings by half its count, more than the margin a swap needs.

Simulated (1,181 pages, 900 slots, 16,200 asking cells a readback spread log-normally, Poisson counts):

| Fade a readback | Swaps a readback, still | Share of pixels held 8, 16, 24 readbacks after 30% of the view changes at once |
| --- | --- | --- |
| 0.75 (was) | 3.2 | 97.6%, 98.3%, 98.3% |
| 0.9 | 0.02 | 91.1%, 95.6%, 97.2% |
| 0.9, and 0.5 once unseen for five readbacks | 0.03 | 96.9%, 98.3%, 98.3% |

Built: the last. It holds for asks spread that way only: a hard case (4090, still camera, relief on, the eye a hand's
width from a cliff) kept baking ten pages a frame, 13 ms. Its asks have a far longer tail: 594 pages serve 99% of the asking cells, 700 more the
last hundredth, each seen by a cell now and then. No average ranks those, and every time one shows up it is worth more
than one that has not for a while.

What others do with a pool too small for the view: a current engine's docs (its 5.9 manual, "Virtual Texture Memory
Pools") lower the detail of every page at once (a residency mip bias) or grow the pool, up to a cap. Both are for a cache
whose miss shows a blurry page. Here a miss shows the exact picture and costs the blend's time, so a page is worth its
place when that time comes to more than its bake: rent or buy (ski rental), the rule that costs at most twice the best
choice made knowing the future. Baking a texel and blending a pixel cost about the same (17.6 and 13.5 ns on the 4090).

Built: with every place taken by a page that is asked for, another one gets in once the pixels it missed come to a slot's
texels (272 x 272), or come fast enough to do so within the 90 frames an ask is remembered. Places nobody asks for are
taken at once, as before. Simulated with that log's spread (1,300 pages asked for, 819 places, 6,700 asking cells):

| Rule | Bakes a frame, still | Pixels held, still | Held 0, 4, 40, 80 readbacks after 30% of the view changes | Bakes for that change |
| --- | --- | --- | --- | --- |
| Rank, fade 0.75 (the 4090's log: about 10) | 13.2 | 99.6% | 89%, 99%, 99.6%, 99.6% | 5,071 |
| Rank, fade 0.9 and 0.5 | 11.2 | 99.6% | 89%, 99%, 99.6%, 99.6% | 4,485 |
| The same, and a place must pay for its bake | 0.06 | 99.7% | 89%, 92%, 93%, 99.7% | 289 |

The same close-up path traced, relief off (same day's log: 1,650 pages asked for, 391 of them serving 99% of
20,660 asking cells) baked its whole budget of 16 pages every frame, 15 ms. Simulated with that spread, and with some of
the pages leaving the view at every readback:

| View | Bakes a frame, rank (the log: 16) | Bakes a frame, paying | Pixels held, rank and paying |
| --- | --- | --- | --- |
| Still | 15.9 | 0.01 | 99.8%, 99.8% |
| 0.2% of the pages leave a readback | 15.8 | 0.8 | 99.8%, 99.7% |
| 1% | 15.4 | 2.9 | 99.7%, 99.4% |
| 3% | 16.0 | 5.3 | 99.5%, 97.7% |

Standing on the valley floor (path traced, 1.7 m over the ground, still) is the same case: 1,554 pages asked for, 352 of
them serving 99% of 16,400 asking cells, 960 bakes in 60 frames, which is the whole budget, 13 to 15 ms a frame. With that
spread: 15.0 bakes a frame by rank, 0.04 paying, 99.8 and 99.9% of the pixels held; 0.8, 2.9 and 5.2 a frame at the three
turning rates above. The slope beside it baked 8 to 11 a frame.

So 900 places hold what 99.8% of the pixels read and the pool need not grow; the rest take the blend.

#### A page that goes unseen for a moment (24 Dec)

At walking height with a still camera the store still baked: 0.8 to 1.2 pages a frame, 1.1 of the floor view's 48 ms (4090,
raster; 809 pages asked for, 422 of them serving 99% of 21,250 asking cells). The rule above asked a price only when every place
held a page asked for in the last 90 frames. Such a tail page is seen by a cell once in several dozen readbacks, so it is
forgotten, then ranks behind every asked-for page (the distance rule alone wants it), gives its place up and is asked for
again a moment later.

Built: a page asked for in the last 600 frames and still in view gives its place up only to one that pays for its bake. A page
out of view, or not asked for in that time, goes first and at once. A current engine's pool keeps pages the same way, by the
frame of their last request (its 5.9 manual, "Virtual Texture Memory Pools"), without the price. Simulated with that
log's spread and 800 places (a cell's counts Poisson, a share of the asked pages leaving the view at every readback):

| Pages that leave a readback | Bakes a frame before | Kept 300 frames | Kept 600 frames |
| --- | --- | --- | --- |
| None, still | 0.70 | 0.02 | 0.01 |
| 0.2% | 1.4 | 0.85 | 0.81 |
| 1% | 4.2 | 4.1 | 4.0 |
| 3% | 11.1 | 11.3 | 11.3 |

Pixels held: 99.99% or more in every row. Had pages out of view kept their places too, 3 to 5% of the pixels of a turning
view would have waited for a page.

#### What a trade takes away (24 Dec)

The usual high view asks for more pages than the cache holds, and baked there too (0.1 to 1 page a frame, still camera). The
price above counted only what the new page would save. What the page that makes room had saved until then was left out, so with
two pages worth the same the one outside always paid in the end, went in, and the other started to pay: a trade for ever, a
bake each time, and no pixel better off.

Built: at every readback each waiting page's account loses what the page that would go next served in the meantime, and stops
at zero. Two pages of a kind then never trade; one clearly worth more still comes in, after about as many frames as its gain
needs to pay for the bake. This is the one-sided cumulative sum test (E. S. Page, Continuous Inspection Schemes, Biometrika
1954), which finds a lasting change in a noisy count without a fixed window. A missing page's pixels read by the next coarser
page count fifteenfold on both sides, as they did in the price: that is what they cost once the coarser page goes too.
Between pages last asked for in the same frame the one that serves the least goes first.

A page whose pixels come fast enough may still come in before it has paid, but that rate is taken over 20 frames at least, the
ten readbacks the counts average over: an account just emptied took one lucky pixel for a rate.

Simulated with the high view's spread of asks and 819 places. The simulator trades more than the engine did before, so read
the columns against each other:

| Pages that leave a readback | Bakes a frame, price alone | Bakes a frame, price less what goes |
| --- | --- | --- |
| None, still | 13.6 | 0.23 |
| 0.2% | 14.2 | 1.5 |
| 1% | 14.9 | 6.4 |

Pixels that run the whole blend fall from 0.21 to 0.11% (still); pixels that read the next coarser page rise from 0.33 to
1.3%. Those are the pages of a few pixels that no longer take turns.

### Cheaper terrain hits for path-traced bounces (8 Dec)

Ask (coordinator, from the register survey docs/ideas/pt-register-survey.md on the inline-shadow branch): the
TerrainMaterial3D closest hit is 311 k instructions with 28 k spilled VGPRs, about twice the base material.

Research (latest first):
- Assassin's Creed Shadows (Advances 2025, "Raytracing the world of Assassin's Creed Shadows"): hit materials are
  unified PBR constants; tri-planar materials are baked into atlases and terrain hits read a world-space texture
  atlas updated in patches round the camera. Specular hits reproject to the G-buffer where they can.
- Unreal (hardware ray tracing tips, current docs): Ray Tracing Quality Switch Replace swaps parts of a material for
  cheaper logic in every ray tracing hit (its example drops the normal map and simplifies roughness).
- id Tech 8 (Advances 2025): hits shade through the raster's own lighting code, multiple bounces from cached
  irradiance; no material LOD.
- Indiana Jones (NVIDIA, 2025): the win in the main trace was live state (222 to 84 spilled bytes, 15%), not
  material LOD.
- Our own: the VT already is AC Shadows' atlas; RAY_PATH_FOOTPRINT (PR 440) already floors bounce footprints.

Step 1 (built): a diffuse bounce whose footprint's page is not resident reads the next coarser resident page (a side
page's falls back to the pages from above), down to the coarsest level, which is always resident, instead of the
whole layer blend. Setting rendering/terrain/virtual_texture/bounce_coarser (shader build time, on). This saves
executed instructions on bounces only; the shader's static size and spills stay, because primary hits still need the
blend.

Measured (grass bench --terrain-material, GRASS_DIAG=nofog,nograss, 480 x 270, 4 spp; RADV navi31 through
tools/rt_shader_stats): the TerrainMaterial3D closest hit is 388.4 k instructions and 38.0 k spilled VGPRs with both
switches off, 387.4 k and 37.9 k with both on (-0.3%). Frames match at 104 dB (no VT in that bench, so the bounce
fallback does not run there). As expected, step 1 saves executed work, not static size.

Compiled-in features (rendering/terrain/compiled_features, shader build time, on): the 5 material switches that
branched at run time (geology, dune tone, granule ripples, bare soil, face multiplanar) become constants, so a switch
that is off removes its code from every pass. The rest of the shader's features were already compiled in or out by
the builder; the remaining run-time branches test scene data published by other systems (stand, cover, frost, canopy
and sky maps, cliff and bank relief), which change at run time and stay uniforms. The VT makes the blend's features
moot at run time on pixels that read pages, but not for registers: the code still counts toward the shader's
allocation, which is what the bounce ray type (step 2) would fix for bounces.

Step 2 (proposed, path tracer core): a second ray type for bounces, with a hit group per material compiled with
RAY_IS_PRIMARY false and the blend replaced by the coarsest page, so the bounce shader is small and the primary one
keeps its full detail. Costs: SBT stride 2, twice the hit-group compiles (pipeline precompile thread), the core's
traceRayEXT calls take an sbtRecordOffset.

### Feedback and a smaller cache; bounces without the blend (8 Dec, afternoon)

Smaller cache: S1 at 960 with cache_pages 20 (400 slots, 259 MB instead of 373 MB), debug view Reasons, one launch:
with feedback 80% of the ground's pixels read pages, without it 61% (the rest by distance was spent on pages the view
never shows). Lavapipe's opaque time is flat (-0.7%); the PC decides whether the smaller cache is free.

Bounces without the blend (rendering/terrain/virtual_texture/bounce_pages_only, build time, on): a path-traced
bounce takes whatever page serves it (coarser down to the coarsest, no anisotropy or depth refusal) and never runs the
blend per pixel. With PR 454's bounce hit groups (RAY_IS_PRIMARY compiled false) the blend folds out of the bounce
shader; with one hit group it is a run-time test. Only for a material a Landscape3D's virtual texture bakes
(TerrainMaterial3D.vt_driven, set by Landscape3D): elsewhere there are no pages and the blend stays.
New built-in IN_RAY_TRACING (true in path-traced hit shaders, false in raster) for compile-time splits.

Register cost of the blend (RADV navi31, rt_shader_stats, grass bench with the ground marked VT-driven): the terrain
closest hit spills 37.9 k VGPRs with the blend and 19.3 k without it (pt_pages_only_test, a diagnostic that drops the
blend from every path-traced hit), code size 2.17 MB to 1.17 MB. That is what the bounce hit group gets once PR 454
lands. NVIDIA's guidance (RTX best practices, 2022/2023): separate hit shaders per material model rather than an
uber-shader, simpler shading for secondary hits. Its ray tracing pipelines appear to run every shader with one
register count (Nsight shows the same #Reg for raygen and hits), so the gain is in spill traffic more than occupancy:
the PC measures it before a primary-hit split (the blend as a callable with its own allocation) is built.

Measured with PR 454 merged (9 Dec, local tree, grass bench with the ground VT-driven, RADV navi31, the bounce group
by setting RT_BOUNCE_HIT_GROUP (spec constant 1) true with spirv-opt): terrain closest hit, primary group 273.8 k
instructions, 25.1 k spilled VGPRs, 1.53 MB; bounce group 175.9 k, 17.9 k, 0.99 MB (-36% code, -29% spills). The
remaining bounce spills are the post-blend overlays and the path tracer's own state, not the blend. The primary group
keeps the blend (pixels the pages refuse: not resident, >8:1 footprints, depth refusals, near scree); cutting it there
means either a coarser page instead of the blend (a visible loss while pages stream, so not without Paulo's pick) or
the blend as a callable with its own allocation (path tracer core). PC line: next-batch-terrain-vt.md, bounce hit
groups on for the s1_pt launches.

Bounce light fix (9 Dec). The 4090 (build 1a71b98d) halved S1's path-traced frame with bounces from pages only
(136 vs 272 ms median), but the frame was 4% darker (35.4 dB against the blend; shaded ground -17%, sunlit rock -1%).
Cause: with no blend to fall back on, tm_vt_sample took side-page texels the side bake had left empty. A side bake
keeps only the faces that pick its side and clears every layer to zero elsewhere, so canyon-wall bounces read black
ground, and texels at a page's edge filtered part-empty. Now such a hit falls to the pages from above (they hold every
point of the ground), and a part-baked texel is divided by its baked share, as premultiplied alpha is (every layer is
cleared to zero, so the filtered value is the baked one times the share). Primary hits and raster are unchanged.
Checked on the cloud through a temporary raster build where every pixel read the pages as a bounce does (S1, 960):
before the fix the right half of the frame was 1.5 to 4.8 levels darker and 8.9% of pixels off by more than 8; after
it the frame matches the normal one within one level in every tile (mean 71.8 vs 71.7).

That fix was real but not the cause: the 4090 rerun (d5117884) was still 4.1% darker, the shade 11%, 35.38 dB. The
raster check read pages at screen footprints, not a bounce's. RAY_PATH_FOOTPRINT after a diffuse scatter is the hit's
distance, so a bounce hit 5 m away wants a 5 m texel, past the coarsest level (the valley's: about 2 m, the smallest
level whose pages cover the world 8 x 8). tm_vt_sample found no level there and returned nothing; the blend runs then,
but pages-only bounces have none, so most terrain bounce hits shaded black ground. The ratio of the two PC stills
matches: grey on sunlit faces, darkest in the gorge, lit only by bounces. Bounces now clamp to the coarsest level
(always resident, read through its second mip); primary pixels keep the blend past it. A steep face that falls to the
pages from above also keeps its own normal, not the up normal of the ground those pages see.

### Neural texture compression for the source layers (RTXNTC)

NVIDIA's SDK (v0.10.0 beta, https://github.com/NVIDIA-RTX/RTXNTC) stores a material bundle at about 5 bits a texel
(40 to 50 dB PSNR) against about 24 for BCn. A 2K bundle: BCn 12 MB; NTC 2.5 MB on disk, and 12 MB (on load) or
2.5 MB (on sample) in VRAM. Inference on sample needs cooperative vectors (`VK_NV_cooperative_vector`; Ada
recommended), with a DP4a fallback that is very slow.

What the virtual texture changes: the source scans are now read only by the page bake (16 pages a frame at most)
and by the per-pixel fallback (steep faces, relief, near scree, edits). Inference on sample is therefore affordable
for the bake: the scans could stay NTC-compressed in VRAM (about 5x smaller than BC) at a cost paid per page, not
per pixel. The fallback paths still sample per pixel and would need inference on load (BC in VRAM) or their own
BC copy.

Order, when VRAM becomes the limit:
1. Inference on load for every scan (disk and download about 5x smaller, no shader change, any GPU).
2. Inference on sample in the bake pass only, the fallback on BC: needs the SDK's shader library in Godot's
   shading language or a compute bake, and the beta's licence checked before shipping.

## The ground shader's size (8 Dec)

Nsight on the 4090 (landscape S1, raster, shader profiler): one fragment shader, the ground's, took 97% of the
opaque pass (one 31 ms indirect draw), 182k SASS instructions, top stall "No Instructions" (41%): instruction-cache
misses, not memory (DRAM 2%) nor registers. NVIDIA's note on the stall ("Improving GPU Performance by Reducing
Instruction Cache Misses", 2024): the hot code's footprint, mostly from unrolling, overflows the cache as warps drift
apart; cut unrolling of the large loops. Most S1 pixels already read pages ("Reasons" view), so the per-pixel blend is
not the cost; the code's size is.

Measured on the same GLSL with RADV (navi31, offline, the size proxy; tools rt_shader_stats with vert/frag): 143.7k
instructions, 735 KB. Each function stubbed in turn: the cliff relief (tm_cl_normal) and rock detail
(tm_rock_detail) each inline their height four times for central differences, about 32k together; the mud block
(about 54k) and ripples are large but gated off at S1.

Built: shading language `[[dont_unroll]]` (SPIR-V DontUnroll on Forward+, plain loops elsewhere) and those four
taps from one call site in a kept loop, plus the Worley and ledge-shadow loops: 111.98k instructions, 571 KB (-22%),
the same arithmetic (summed with signs: a first version kept the taps in an array indexed by the loop, local
memory on GPUs, and lavapipe's LLVM never finished compiling it). Cloud S1 (lavapipe, 960, 10 settled frames): Render
Opaque Pass median 3,651 -> 3,104 ms (-15%; two launches of the old build differ by 0.6%), image 39.7 dB against the
old build where two old launches give 41.5 dB, same TAA edge noise, no structure. Setting
rendering/terrain/material/compact_shader_loops (on; main's name for its compile-time loops, 8 Dec) leaves the loops to the compiler when off, for a PC A/B in one build.

Step 2 (8 Dec night): the layers' layer-invariant terms hoisted. Each of the five layer functions (tm_rock, tm_scree,
tm_soil, tm_alluvium, tm_sand) worked out the same 9 m and 2.2 m tone patches and, untextured, the same five-octave
clod bump (four value noises an octave) from the same point, normal and footprint: the same result recomputed and its
code inlined again per layer. tm_layer_common works them out once a pixel (in the blend only) and passes them in;
same arithmetic. RADV: 111.9k -> 99.0k instructions (-31% from the first measure). With scans (the PC) only the tone
patches were per layer, so the cut there is smaller.

Step 3 (9 Dec): the cliff relief's remaining duplicate call sites. Re-attributed by stubbing each function (RADV): the
fragment shader drew the relief's normal twice (the full relief for the roughness's slope variance, then the drawn
normal), each a four-tap loop with the whole relief inlined, and the ledge-shadow march twice (once in the blend per
pixel, once after it for faces read from the pages), each with two inlined copies of the coarse relief. Now
tm_cl_normals takes both normals' eight taps in one kept loop (the first four only when the variance is wanted), and the
march runs once after the blend for both paths: the blend per pixel keeps the normal it tested (tm_cl_lit_n), and the
shadow multiplies SUN_SHADOW, since the rock detail's stones may have shaded it before. Same arithmetic. RADV: 99.0k ->
90.2k instructions, 508 -> 464 KB (-37% from the first measure; the folded march start below measured 87.4k). Cloud S1 960 against step 2: 60.5 dB, max 17/255 on
0.001% of pixels; opaque 3,457 -> 3,277 ms median, but across builds that also merged main, so only the size is
claimed. A first version folded the march's start into its loop (step -1, `continue`): lavapipe's LLVM spent 20
minutes on one pipeline, so the start keeps its own call. main's TM_COMPACT_LOOPS replacements (compile time, PR 442)
no longer matched these loops and warned; the table is gone and its setting,
rendering/terrain/material/compact_shader_loops, now drops the [[dont_unroll]] marks.

## The path tracer's camera hits (23 Dec)

Valley, path traced, 4090 (A22): the camera's rays cost 60 of 78 ms, and leaving the blend out of every hit shader took
that to 24, but reading the pages saved only 1.5. A hit whose page serves it still runs in the shader that holds the
blend: 226,800 instructions and 252 registers against 45,000 and 144 without it (RADV).

Others: Unreal's Ray Tracing Quality Switch gives ray traced hits a cheaper material by hand and accepts the
difference (5.x docs); RTX Remix bakes a terrain's layers into one material for its rays (docs, current); id's advice for
DOOM: The Dark Ages is few, small hit shaders, sorted (SER). All choose per material.

Measured first (landscape_edits view.gd, steep ground, TERRAIN_VT_STATS=1): pages serve 98.8% of the camera's ground hits
exactly; the other 1.2% (a page that holds another face) lie in nearly every tile. The raster's way, a small shader per
tile once no pixel of it needs the blend, switched 1 tile of 64. So the choice is per hit:

- A material that reads `RAY_CHEAP_HIT` gets a third hit group (record 3 of its slot) with it true at compile time. The
  ground leaves the blend out there and reads its page with the same tests as the whole shader.
- Where the page does not serve the hit the shader writes `NEEDS_FULL_HIT`; the closest hit answers with its distance and
  touches nothing else of the payload, and the raygen traces that ray again from just short of the hit with the material's
  own hit group. With SER the second trace has its own reorder, so those few rays run together.
- Bounces, peels, probes and shadow rays never see the cheap group.

Measured in the cloud: on against off differs as much as on against on (29.6 to 29.7 dB at the bench's noise, block
means within 0.5 of 255). RADV, offline, the frame's variant: the ground's closest hit is 189,500 instructions, the cheap
one 148,000 (bounces: 138,400). What is left is the overlays after the blend and the
hit's own set-up and lights (48,400 on a plain material).

Overlays: snow, trails and turned soil, salt bloom and rime keep only their test in the cheap build, and a hit that has any
asks for the whole shader. 126,000 instructions, and 9,700 spilled registers against the whole shader's 16,300 (13,900 with
the overlays in). Rain's wetness and frost stay in: a map read and a few sums, and rain covers all ground. With 60 mm of
snow on the same view on against off again differs as on against on. So does a view with 20 mm of rime on one
side and sea salt on the other (`--rime=20 --salt=0.8`, 25.9 dB against 25.8).

Where most hits would be refused (a snowfield, a cliff its pages do not hold, pages not ready) they would each be traced
twice. So one pixel of every 8 x 8 cell tries the cheap group each frame and leaves its answer in a buffer (set 0, binding
64); the others of a refused cell start with the whole shader.

`rendering/pathtracing/cheap_camera_hits` (on), switchable at run time. `view.gd --page-ab=N` draws on, off, on, off in
one launch.

## The ground round a character (24 Dec)

GroundSurface3D draws the ground round a character itself (32 m across), so that it can be pressed, dug and wetted. That patch
never read a page: its prints change all the time and a page does not hold them. A player standing in the valley sees mostly
patch, and all of it took the blend per pixel.

Others: Call of Duty's terrain always has a page to fall back on and never blends layers at the pixel (Etienne, SIGGRAPH
Advances 2023); Assassin's Creed Shadows shades its rays' terrain hits from a world-space atlas (SIGGRAPH Advances 2025); RTX
Remix bakes the layers into one material for its rays (docs, current). Unreal projects lay tracks over the runtime virtual
texture's result or write them into its pages. No newer talk (GDC and SIGGRAPH 2026 searched) says how a path tracer shades
ground that deforms.

Most of the patch is untouched, and there it draws the very ground the pages were baked from. So the choice is per pixel:
`tm_patch_touched()` reads the deform field at the point (pressed or raised by over 6 mm, water, a tint) and asks for cracks,
laid mud and sand with real ripples. Anything found takes the blend and the mud, print and water code as before; the rest
reads its page. The bed's own fixed roughness (up to 3 mm) is in that field everywhere, so it does not count as a mark: its
slope goes on top of the page's normal.

Allowed to read pages, the patch still found almost none that matched ("another face's depth", the side debug view). The bake
drew the landscape with the vertex code that sinks it under the patch, so every page baked near a character held ground lower
than it lies, and kept it after the character had walked on. The bake leaves that code out now.

The patch is also finer than the landscape its pages were baked from (a vertex every few cm against one every metre or so),
so it has hairline ledges and creases the page lacks. Where the cliff relief's own normal is over 37 degrees from
the page's, the pixel takes the blend. In raster its ledge shadows are marched, not
read from the page's horizon; the path tracer traces them as before.

Hairline cracks of the rock detail look fainter from a page than from the blend in a small picture. The blend is what errs
there: it samples a crack a third of a pixel wide at one point and draws it black and a whole pixel wide. The same view at 16
times the pixels, averaged down, shows the faint line the page gives.

The path tracer's cheap camera hit then works on the patch too. A touched hit writes `NEEDS_FULL_HIT`, and since an untouched
one has none of them, the cheap build leaves the mud, prints and water out. `RAY_CHEAP_HIT` is readable in functions for that.

Setting: `rendering/terrain/virtual_texture/patch_pages` (on, read when the ground shader is built).

`TERRAIN_VT_STATS=1` now splits "not held by pages" by cause.

How much of a view it is (the landscape bench's valley, no plants, rays traced against the generator's own heights in the
cloud; every bounce already reads pages only):

| view | the camera's ground hits on the patch | median distance of a ground hit |
|---|---|---|
| floor | 45% | 57 m |
| slope | 57% | 13 m |
| cliff (0.7 m from the wall) | 70% | 0.8 m |

The 4090's own count without plants (A34, 24 Dec), camera ground hits not held by pages: floor 45.7%, slope 52.2%, cliff 10.0%.
So the count above was right for the floor and the slope and wrong for the cliff, whose wall is mostly served already.

On the 4090 (A33, floor view with plants, which hide much of the near ground) 17 to 23% of the camera's ground hits were not
held by pages, 0.1% waited for a page and 0.3 to 1.8% found one that holds another face. No face is too steep: max_slope is
90 degrees since the side pages.

### The patch's two shaders in raster (24 Dec)

Reading a page is not enough in raster: a pixel that takes that branch still runs in the full shader, 136,447 instructions
and 252 registers with spills, against the page shader's 16,124 and 120. On foot this ground is much of the view, and
grass in front cuts it into slivers, each shaded in whole 2 x 2 quads: the valley's opaque pass takes 20 to 22 ms at walking
height on the 4090 (A33), and the meadow's, nine tenths plants, under 3.

So the patch is split as the landscape's tiles are ("What the split's last pixels cost"): GroundSurface3D gives its instance a
page material and a pick material of its own, made from the patch's copy of the ground's, with the patch's vertex code. The
pick runs `tm_patch_touched()`, the page lookup and the relief check, depth only, and marks the pixels the page shader may
draw. Marked ground, ledges the page lacks and missing pages keep the full shader. The page shader drops the print, mud
and water code, which returns nothing on unmarked ground. The patch follows its Landscape3D (`TerrainMaterial3D.get_page_draw()`),
so the split's switches and the pages-only and flat diagnostics reach it too.

Setting: `rendering/terrain/virtual_texture/patch_page_shader` (read every frame; off since 24 Dec 2026). On an RTX 4090 the split costs
more than it saves: opaque pass with it and without it, 1920 x 1080, one launch, 31.1 and 24.7 ms on the valley's floor, 14.3 and 12.1 ms on
its slope. Test:
`view.gd --patch=coarse --ab=terrain/virtual_texture/patch_page_shader`; `--split-view` paints the pixels the page shader draws grey.

## Every pixel from a page (24 Dec)

The 4090's count of what the raster ground's pixels need (TERRAIN_VT_STATS, batch 4, the valley with plants): the high view 99.4 to 99.8%
served by their page, the slope 95.1%, the floor 82.5% (9.8% scree with its stones in view or a ledge the page lacks, 7.6% a page of
another face). All others took the blend, and so did the whole patch round the player, served or not, since one shader holds both ways.
With pages alone (`raster_pages_only_test`) the high view's opaque pass fell from 15.0 to 5.5 ms and the picture differed no
more than two shots of the same settings do, bar 0.03% of the pixels.

So the blend was still a second way to draw the ground, where shipped virtual textures have none: Call of Duty never blends layers at
the pixel and falls back on a coarser page down to one that is always there (Etienne, SIGGRAPH Advances 2023); Unreal's runtime
virtual texture is all its landscape material reads, with details, tracks and water on top. Nothing newer found on terrain (GDC,
SIGGRAPH 2026, Graphics Programming Conference 2025; no published ground times for this generation's open worlds).

`rendering/terrain/virtual_texture/always_pages` (on, read every frame) does the same here for the landscape and the patch, in raster and in the path tracer:

- **Missing page:** the next coarser one held, down to the coarsest, which always is.
- **Page of another face:** its colour, or that of the ground from above, with the relief's own normal.
- **Scree stones in parallax:** pages whose texels could hold them (under 8 cm) are baked without them (the rock's
  joints stay in the page), and the shader that reads such a page adds the stones' parallax, normal and colour to it. Coarser pages hold them, as before. So the blend and the
  page draw them with the same code. The full shader does so too, which spares path traced camera hits on scree the blend.
- **Moraine stones over the turf:** where they show, the page's colour before the turf's tint is theirs.
- **Prints, mud, water, cracks, laid soil:** the patch's page shader keeps their code; they always lay on top of the blend's result. The
  field's slope tilts the page's normal, on a print's wall too.
- **Ledge shadows:** the page's horizon toward the sun, also while the pages of the next sun position bake. Tried and dropped
  (24 Dec), in the cliff view below: marching the ledge shadow where a page's depth is refused (8% more shader; of the 73
  pixels it changed, 58 moved away from the blend's picture), and trying the page of the normal's second side first (22.0
  to 21.2% of such pixels, with ragged pixels at the seam).

Nothing is picked, so the depth-only pick, the stencil and the second draw go, as does the wait for reports before a tile
changes shader. The blend stays for the bake and, in raster, until the first pages are ready.

**The depth pass that writes normals (24 Dec).** Ambient occlusion, reflections and GI read the normals and roughness of the depth
pass, which so runs each material's fragment shader. That pass kept the full ground shader, as it did under a split, where the
page shader's pixels are only known after it: such a view paid for the blend once a pixel, whatever the colour pass saved. Nothing is
split now, so where a colour material draws a whole surface the normals pass draws it with that material too
(`RenderForwardClustered`, `is_color_whole()`), and the effects read the normals the colour is lit with. Pages, shadows and
views without those effects are as before; Mobile has no such pass. `normals_surfaces_color` in the
performance feature counters says how many surfaces it reached, and `view.gd --raster --ssao --patch --pages-check` fails if none.

**Path traced camera hits.** The short hit shader (`cheap_camera_hits`) still draws what its own page holds. A hit it refuses
(prints, scree in view, another face, a page not held) used to run a second shader with the whole blend; that shader now
draws as the page shader does, the same page reads with the same things on top, and the blend leaves the path tracer. On RADV
that second shader goes from 120,326 to 94,803 instructions and from 9,252 to 7,925 spilled registers; the short hit and the
bounces keep their size. Until the first pages are baked such a hit, and a bounce, takes the rock's or the soil's mean colour by
its slope (it was black at a bounce).

`view.gd --patch=coarse --uplift=4` draws cliffs close to the camera: of 11,480 path traced camera hits 79% need the short shader
alone, 13% things laid on their page, 8% a coarser page, none the blend, none is without a page. There the patch's own blend put
a pile of scree at a rock's foot that the landscape under it, drawn with its blend or from its pages, does not have; from pages
the patch shows what the landscape does.

**Snow in the short hit.** The short camera hit asked for the second one wherever any pack lay, so snowy ground ran both
shaders: with 40 mm of snow 4,956 of 4,957 hits (now 1,023, as many as without snow). It now lays the pack and its sparkle itself
(`rendering/terrain/virtual_texture/short_hit_snow`, on). Its page holds what they read of the ground, the rock's and the bare
soil's shares. The rest are the normals, which would hold nine registers through the whole shader, so they are kept packed.
On RADV the short hit goes from 64,608 to 70,546 instructions (188 to 192 registers before scheduling, 18,688 to 19,456 bytes of
scratch); a snowy hit no longer runs the second, 90,914 more. Dry ground pays the few registers, so it is to be timed there too. Rime and salt still ask for the second.

**A coarser page in the short hit.** A hit whose own page was not there asked for the second shader, which then read the next
coarser page: 4% of the camera's hits on the valley's floor, 8% in the high view, 15% on the slope and 41% at a cliff just after
the camera got there. The short hit has that lookup's loop already, so it now goes on to the coarser page itself
(`rendering/terrain/virtual_texture/short_hit_coarser`, on): 216 instructions more of 70,546 on the landscape (RADV). Round a character
it also turns a ledge's face to the relief's own normal instead of comparing the two and asking (72 of 81,332). On the landscape
that takes 21 registers more, so a ledge there still asks when a page not its own answers.

**The count.** Each ground pixel's report says which shader wrote it. `Landscape3D.get_stats()` sums them, and the landscape bench
prints `GROUND_PIXELS` after its timed frames with the share on the full material and without any page: both must be 0, and the line says
WRONG if not. `view.gd --raster --patch --pages-check` fails if a pixel takes the full material with the setting on, or if none does
with it off.

## Fewer bakes while walking (24 Dec)

On an RTX 4090 (batch 6, raster, 1440p from 1080p) walking up the valley at 4 m/s costs 39 ms more a frame than standing at its start
in the slow stretches: the opaque pass 23, for the pixels without a page (`always_pages`, above), and the bakes 10.9 against 0.1,
960 in 60 frames, the whole budget. That is 0.68 ms a page. Still only 33 to 60% of the asking pixels found their own page, at 4,300 to 4,800 pages asked for.

Why so many: the ring of ground a level serves reaches from d to 2d, so at speed v it is renewed every d / v seconds, half a
second for the nearest. A bake there serves its pixels for 20 frames, one ten metres off for hundreds. Asks were ranked by pixels alone,
which puts the nearest first.

**What others do.** Call of Duty's terrain bakes 4 pages a frame on phones and 20 on fast PCs, biases against its finest pages by the
camera's speed, and never asks for more than a third of its cache (Etienne, *Large Scale Terrain Rendering*, SIGGRAPH Advances 2023).
Unreal throttles its page updates a frame (`r.VT.MaxUploadsPerFrame`) and, for a pool too small, lowers the detail of every page
(residency mip bias; its 5.x manual, "Virtual Texture Memory Pools"). Nothing newer found on pages under a moving camera (GDC and SIGGRAPH 2024 to 2026).

**The replay.** The valley's walk (213 m, 3,200 frames at 60 a second, 1440p) was recorded: the camera and the heights round it. One pixel in 64 is
cast each second frame and asks as the shader does; the page choice of `update()` runs on that. Standing it asks with 16,651 cells, the
4090's log has 16,657. "Slow" is ground under 512 pixels a second on the screen, 75% of the cells.

| Rule | Bakes a frame, mean and 95% | Cells on their own page | Slow cells |
| --- | --- | --- | --- |
| 16 a frame, by pixels (was) | 5.9, 16 | 90% | 94% |
| 3 a frame, by pixels | 2.8, 3 | 71% | 83% |
| 16 a frame, every ask half a level coarser | 4.7, 15 | 48% | |
| A bake must first be paid for in missed pixels, no limit | 5.2, 16 | 89% | |
| Ground over 1024 pixels a second asks for coarser pages, 3 a frame | 2.7, 3 | 75% | 88% |
| **3 a frame, by pixels over (1 + pixels moved a frame)** | 2.8, 3 | 79% | 94% |
| The same, 2 a frame | 1.9, 2 | 73% | 90% |

A bias on every page blurs what stands still as much as what rushes past, so it lost. Biasing by speed in the shader gained nothing over ranking by it,
and ranking changes no pixel once the pages are in.

**Built** (`rendering/terrain/virtual_texture/steady_bake_budget`, 3; 0 turns it off):

- A frame bakes at most 3 pages, 2 ms on the 4090. The asks are ranked by pixels over 1 + the pixels a frame their ground moves on the screen for the
  camera's motion (its turning left out: that changes no page's level).
- The full `bake_budget` (16) is back for 30 frames once more than a quarter of the asking cells find neither their page nor the next coarser one: after a
  cut or a fast turn, and at the start. From nothing, 80% of the cells have their page after 30 frames, as many as before to within a few frames.
- Pages nobody asked for, the prefetch round the view, take one a frame, and only where no asked-for page is waiting.
- Stale pages (a tile drawn finer, the sun half a degree on) come after every missing one, which a walk never runs out of: the last of the three bakes goes
  to one of them while any waits. Edited ground asked for (a crater, a road) has the full budget until it is baked, since its pixels have no page of their own.
- Only with `always_pages`. Where a pixel without a page runs the blend, it costs more than its bake.

**Counted in the engine**, the same walk in the valley with the cells cast on the processor (120 m at 4 m/s, 1,800 frames):

| `steady_bake_budget` | Pages baked a frame, mean and most | Cells on their own page | On the next coarser one | Most pages asked for | Frames with the full budget |
| --- | --- | --- | --- | --- | --- |
| 0, whole walk | 4.4, 16 | 94.4% | 5.3% | 2,306 | all |
| 3, whole walk | 2.5, 16 | 89.1% | 9.3% | 2,231 | 30 of 1,800 |
| 0, worst 120 frames | 11.6, 16 | 80.3% | 19.2% | 2,306 | all |
| 3, worst 120 frames | 6.3, 16 | 62.5% | 30.3% | 2,231 | 30 |

The 30 frames with the full budget are one steep stretch at the end of the walk; every other frame baked 3 at most. No stale page that a pixel asked for
was left waiting. The sun's shadow in a page nobody looks at closely can lag a long walk by some seconds, since those share one bake a frame.

**Pictures**, a walk of 14 m in 36 frames past a cliff (23 m/s, 480x270), 3 bakes a frame against a cache that has every page: in six stills
24 to 102 of 129,600 pixels differ by more than 8 of 255, on a far cliff and at the picture's edge; the mean difference is 0.01 to 0.18 of 255.

`get_perf_feature_counters` counts the bakes (`ground_pages_baked_total`) and the frames with the full budget (`ground_page_bursts_total`).

## A frame's pages baked together (28 Dec)

On the 4090 a page took 0.85 ms on a walk, 2.5 to 2.9 ms a frame. That is not its pixels: 272 x 272 of them are about 2,300 groups
of 32, a small part of what the card runs at once. The time is waiting. A page was drawn into one scratch target, compressed out of it and copied
into the atlases before the next could use the target, and `RD_GRAPH_STATS=1` counts 6.9 levels a page (a level waits for all of the one before).

**What others do.** Unreal hands a frame's runtime virtual texture pages to the renderer as a batch
([FRenderPageBatchDesc](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Renderer/FRenderPageBatchDesc)).

**Built** (`rendering/terrain/virtual_texture/bake_group_size`, 4; 1 is one by one). Up to four pages (two on Mobile) go together, each with a scratch target of its own: all draws, then all second mips,
all blocks, all copies. Three things kept them in series:

- The one scratch target. Four take 4 x 2.3 MB, and the compressed blocks 4 x 0.7 MB.
- The copies into an atlas: two into the same texture wait for each other. `RenderingDevice::texture_copy_regions()` records
  any number of regions into one texture as one command.
- The draws, through buffers nobody writes. The shader declares four writable buffers (texture and page feedback, the prepass' occlusion lists)
  that a page's bake or a shadow pass never writes. It got stand-ins for them, and the graph ordered every such pass after the last.
  `RenderingDevice::storage_buffer_set_stand_in()` marks those: they order nothing.

And a page's shader is its own: `IN_BAKE_PASS` was read at run time, so each bake pipeline carried the camera's code too, stones, prints and page reads.
It is now a constant of the pipeline (RADV, navi31: 29,180 instructions against 36,567 to 58,469 in the valley).

| 231 pages in one test, 16 a frame and more | Levels in the fullest frame | A page |
| --- | --- | --- |
| one by one | 1,627 | 6.9 |
| four together | 415 | 1.6 |

The picture is the same to the last bit. `ground_bake_groups_total` counts the groups, `TERRAIN_VT_STATS=1` prints them. Not timed on the 4090 yet; expected
on a walk, 1 to 1.5 ms of the 2.5 to 2.9.

## Mobile renderer (22 Dec)

Found by the Mobile outdoor work: Landscape3D baked and kept the whole cache on Mobile (160 pages in a 257 x 257 test
scene, resident and ready), but the Mobile scene shader renamed IN_BAKE_PASS to false and BAKE_OUTPUT0..3 to a dropped
local. The bake ran the material's ordinary path into the bake attachments, every page failed the read's checks, and
the debug view (rendering/terrain/virtual_texture/debug_view = Reasons) showed no page reads at all; the image was
byte-identical with the cache on and off. Wasted bake time and memory on the renderer that can least afford them.

Now the Mobile scene shader has the Forward+ bake pass: SHADER_IN_BAKE_PASS from SCENE_DATA_FLAGS_BAKE_PASS in
MODE_RENDER_MATERIAL, BAKE_OUTPUT0..3 as locals written to the four attachments (and depth) when the flag is set, and
RenderForwardMobile::_render_material sets scene_data.bake_pass. Its pipelines are precompiled as on Forward+
(material_bake_prepare / material_bake_is_ready, the use_material_bake pipeline bit; Unreal's PSO precaching), so the
first bake never waits on a compile at draw time. Lavapipe, same scene: the debug view now matches Forward+; cache on vs
off changes the image by mean 0.65 (Forward+ 0.64); Mobile vs Forward+ differs by the same 1.17 with the cache on and
off; with the cache on, the bake adds 5 surface-time pipeline compiles and no draw-time ones. GPU page feedback
(PAGE_FEEDBACK) came to Mobile after this, see "Pages on phones" below. Phone timing waits for real devices.

## Pages on phones (24 Dec)

Mobile had the pages but not what makes them cheap: they were chosen by distance alone, stored in eight atlases, and no
tile ever drew with the page-only shader (0 of 64 in the landscape edit bench, against 2 of 64 on Forward+).

- Four bake layers in five atlases, 5 bytes a texel, against Forward+'s five layers in eight: albedo with coverage, layer
  1's normal and its roughness with porosity apart, layers 2 and 3. The bake and the read share the packing
  (CURRENT_RENDERER in TerrainMaterial3D's shader).
- Compressed on the GPU after the bake (terrain_page_blocks.h): BC where the device has it, else ASTC 4x4 and EAC RG11.
  `BERLENGA_SCANS_MOBILE_FORMATS=1` picks the phone formats on a desktop GPU.
- Pages by view: PageFeedbackRD in the Mobile colour pass. A fragment store costs a tile renderer hidden surface removal,
  so a draw writes in one frame of eight (is_turn()), one pixel of each 4 x 4 cell, and the buffer is read every eighth
  frame. Needs fragmentStoresAndAtomics and 12 storage buffers a stage; without them the distance rule stays. A draw that
  writes is depth tested late, so the ground behind a ridge writes as well, and after it (draws go front to back): each
  cell also keeps the nearest depth (atomicMax), and only a pixel as near as that writes. Without it two full-screen
  sheets asked for the hidden one's page in 86% of the cells (`phone_ground --hidden`).
- The page-only shader for whole tiles, compiled in the background as on Forward+. There is no per-pixel split and no
  pick pass: both need the depth prepass Mobile does not have.
- The cache is 12, 14, 16 and 20 pages a side by quality level (67, 90, 118 and 185 MB), and 4 pages bake a frame.
- The coarsest level is always held, and no page is read before all of it is. At up to 8 x 8 pages over the world, and a
  row and a column more off the page grid, that was up to 81 of the Low level's 144 pages, and a cache of 8 pages a side
  could never start. It takes a fifth of the cache at most now; from 22 pages a side nothing changes.

- Hidden ground is depth tested before it is shaded. Mobile's colour pass writes the depth, so forced early tests would
  write the depth of discarded pixels: a crossfading MultiMesh left holes in what was drawn after it. The shader does not
  force them. Both feedback writes (page feedback, texture streaming) run when a draw comes into view and in one frame of
  8, and the camera cut-out's discard only where it reaches; both are specialization constants, so any other draw has no
  write and no discard and the hardware tests it early. Forced early tests would not bring back what a write costs: Arm's
  fragment prepass (Mali-G725 on) stops at a draw that changes coverage and forces them, and at one that asks for helper
  pixels ("Immortalis-G925: The Fragment Prepass", Arm 2024). `tools/early_depth_gate.py` checks it on the compiled
  shaders. The gain is unmeasured until a phone runs it.

`docs/bench/phone_ground` checks all of it and runs on a phone through tools/phone_test.sh.

### Page feedback on by default (RTX 4090, 22 Dec)

Landscape bench raster, 1920x1080, `--fixed-fps 30`, one launch with per-shot switches (on, off, on, off after a
warm shot; settled `--gpu-profile` blocks only):

| | on | off | on (repeat) | off (repeat) |
|---|---|---|---|---|
| GPU frame | 26.95 ms | 27.52 ms | 27.35 ms | 27.40 ms |
| opaque pass | 0.65 ms | 0.70 ms | 0.70 ms | 0.70 ms |

Stills on vs off match at 53.6 dB, the same as on vs on (52.2 dB): no blurred ground. Video memory is the same (the
three 1 MB feedback buffers exist either way). The run printed no page counts; the cloud count (80% of ground pixels
read pages with it on, 61% without) stands. Feedback is on by default; the distance rule stays as prefetch.

## The page search on a worker (24 Dec)

Standing still in the valley, `Landscape3D`'s step took 6 ms of the main thread on the 4090's machine (raster, 1920x1080
drawn for 2560x1440). The bakes were the small part (0.36 ms each on the cloud): the walk over every level's pages for
those within the view's bands kept 6,900 of them, sorted 6,000 missing ones against 900 slots, and the readback's 32,400
requests went through a hash table one by one.

Unreal's virtual textures analyse their feedback and gather the requests on tasks (`FVirtualTextureSystem`, the feedback
analysis and gather tasks), and id's software virtual textures did so on a job thread (van Waveren 2012). Here:

- `_walk_run()` counts the requests and walks the pages between two updates, on a worker. `update()` takes both a frame
  later: the asked-for pages come first anyway, the walk's only fill the slots left. After a cut or before the first
  pages it walks itself.
- A view that did not change keeps its walk.
- The slots look up their priority instead of every wanted page looking for its slot, and the walk's pages are only read
  as long as a slot may be left for one.

Cloud, 2560x1440, the pages and requests of the 4090's log made up: the step goes from 4.7 to 1.5 ms. Crater stills in
raster match to 2 pixels of 1 in 255; with a pool of 121 pages for 107 asked and the coarsest 81, a moving camera differs
by up to 5 in 255 on the way and not at its end.

**What the picture asked for, too (24 Dec).** While walking, `update()` still decoded the readback's counts, faded the old
ones, and ranked the pages, their coarser pages and the relief's on the main thread. `_asks_gather()` now does it at the end
of the same worker task, which is over before the next `update()` starts. It takes the frame it is gathered for
(`asks_frame`), so the ages count as before; `invalidate()` and the getters wait for the worker first.

Cloud, valley, the requests of a 2560x1440 view cast on the processor, both ways in turn every 120 frames of one run, the
main thread's own processor time per frame:

| | gathered in `update()` | on the worker |
|---|---|---|
| standing: the asks / with the search for missing pages after them | 0.39 to 0.48 / 0.45 to 0.56 ms | 0.05 to 0.06 / 0.14 to 0.18 ms |
| walking, 2 to 3 bakes a frame: the same | 0.68 to 0.77 / 0.81 to 0.93 ms | 0.07 to 0.08 / 0.26 to 0.33 ms |

The search after them takes about 0.1 ms longer, as another core filled the table it reads. Waiting for the worker takes
0.001 ms. Same pages: worker and `update()` compared over 8,760 frames, the walk included, 7.9 million pages, none different.

### After a camera cut (25 Dec)

Counted the same way: the camera jumps from the valley's high view to its floor, where not one page it needs is held. Share of
the asking cells that read their own page, the next coarser one, or something coarser still:

| Frames after the cut | Own page | Next coarser | Coarser still |
|---|---|---|---|
| 2 | 2% | 0% | 98% |
| 4 | 9% | 45% | 47% |
| 8 | 37% | 44% | 20% |
| 16 | 74% | 19% | 7% |
| 30 | 95% | 4% | 1% |

Two frames pass before the first request is back, then `bake_budget` (16) pages come in a frame, the most wanted first. Drawing
the full material until they are in was considered in the review of `always_pages` and left out: it is the cost the pages
replace, for all of the ground at once, in the frames that already pay for the bakes. Unreal does the same: raise the page budget at a
teleport, and ask for the pages 10 to 15 frames ahead of a cut that is known (`RequestPreload()`, Epic on its forum, Nov 2025).
Asking ahead is not built here.
