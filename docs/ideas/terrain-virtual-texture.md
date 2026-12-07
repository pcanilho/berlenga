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

(none yet)
