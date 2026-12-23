# Far ring: occlusion and streaming at basin scale

For a world about 56 km across (a 44 km basin inside a 5 to 7 km mountain band; [steep-ranges.md](steep-ranges.md),
"City-scale ring"). The terrain itself (the Landscape3D quadtree, disk tiles, per-tile generator passes, the nested
fine run for the walls) belongs to the mountains work. This note covers the rest: culling what the ring hides, the
shadow cost of the far side, and streaming plants and objects over that much ground. Nothing here may change a
picture. Occlusion culls only what is hidden, and the streamed bands keep the near field as it is today.

## What the engine has

- **Occlusion**: `RaycastOcclusionCull` (modules/raycast). Each frame it builds a low-resolution CPU depth buffer
  by casting Embree rays against occluder meshes (`OccluderInstance3D`), and tests each instance AABB against it in
  `RendererSceneCull` (`OCCLUSION_CULLED`). An instance is culled only when its box is fully hidden. With the
  jittered buffer it goes only after 9 frames hidden. The setting `rendering/occlusion_culling/use_occlusion_culling`
  is off by default. Only the camera pass is culled: shadow casters are not, and the path tracer gathers its own
  list (`rt_geometry_instances`), so traced shadows, reflections and bounce keep the far side. No system is an
  occluder yet, terrain included.
- **Streaming**: VegetationField3D places tiles on CPU workers out to `stream_radius` (200 m; 80 m for the bench's
  cover), with impostor cells farther out and the grass far colour baked into the ground. Rocks have a near detail
  field and a far tier. Past the radius a forest is only the terrain's colour.
- **Measured**: a close block-field view drew about 75 M primitives a frame over the camera and shadow passes; the
  camera pass alone held 47 M before frustum culling. Shadow casters are a large share, and nothing culls them by
  occlusion.

## What the engines teach (primary sources read 29 Nov)

### Occlusion

| Engine / source | Method | Lesson for us |
| --- | --- | --- |
| Battlefield, Frostbite (Hill and Collin, "Practical, Dynamic Visibility for Games", GPU Pro 2, 2011; also Splinter Cell Conviction) | CPU software occlusion. About 6,000 occluder triangles and 3,000 tests, 2.3 ms per SPU over 5 SPUs. Conviction: 512x256 HZB, 22,000 objects in 0.52 ms | The one source that culls with terrain: "conservative triangles for the terrain", regenerated when it deforms. Occluders "should always be flush with or inside of the visual meshes"; bad ones made "large chunks of the world disappear". Shadow casters culled by shaft tests in light space and then in camera space |
| Terrain3D for Godot (docs, "Occlusion Culling") | Bakes the heightmap into an Occluder3D at a chosen LOD (default 4), reading every height so the occluder never rises above the ground at any LOD. About 5 s per region | The same conservative terrain occluder, on our engine's own buffer. Must be re-baked when the terrain changes |
| Godot (docs, occlusion_culling.rst) | Embree buffer as above | "For large open scenes, use a pyramid-like structure for the terrain's elevation." Only opaque MeshInstance3D occluders bake, and moving one rebuilds the BVH. The Forward+ depth prepass already removes most overdraw, so the gain is draws and vertex work, which is our cost |
| Intel software occlusion culling sample | Occluders software-rasterized, occludee AABBs tested | Castle scene: 22,877 to 1,845 draws, 3.75 to 31.5 fps. Buffer cost scales with resolution (1080p 7.8 ms, 320x192 1.9 ms) |
| ezEngine (open source, docs) | Software raster of greybox or occluder components | "Few but large occluders"; the limited buffer resolution can wrongly hide fine detail. A shadow stays when its caster is hidden from the camera, because the light still sees it |
| CryEngine coverage buffer (Crysis 2; third-party reimplementation write-up, GameDev.net 2015) | Last frame's GPU depth, downsampled to 256x128 with max, reprojected; object boxes tested on CPU | Every tree is both occluder and occludee (good for forests), but a one-frame delay leaves "small artifacts", and it costs about 2 ms when nothing is culled. CryEngine's own culling docs had no readable body |
| Assassin's Creed Unity, Anvil (Haar and Aaltonen, "GPU-Driven Rendering Pipelines", SIGGRAPH 2015) | GPU, two phases: last frame's visible set, depth pyramid, retest the rest and draw false negatives; 64-triangle clusters | 2.3 ms GPU and 0.2 ms CPU at 1080p on Xbox One. Per shadow cascade, reprojected camera depth culls 30 to 80% of shadow triangles |
| Nanite, UE5 (Karis, SIGGRAPH 2021) | Two-pass HZB over 128-triangle clusters | Rejects reprojection: "always approximate and not conservative". Two passes are conservative and fail only on extreme visibility changes |
| Unity HDRP 17 (GPU occlusion culling docs) | GPU; an object is culled only when hidden in both this frame's and the last frame's depth | Needs the GPU Resident Drawer (instanced batches). Can cost time when little is culled |
| id Tech 7 (Doom Eternal, SIGGRAPH 2020) | Umbra's CPU software buffer turned into a depth mip chain for GPU triangle culling | A hybrid: a CPU buffer feeding GPU culling removes about 70% of submitted triangles |
| Witcher 3, REDengine 3 (Umbra 3, GDC 2014) | Precomputed visibility "tomes" per tile, streamed with the tiles | 62,000 chunks in a scene, under 500 visible (0.76%), queries about 1.8 ms. About 300 MB of visibility data for an 8 km island. A bake per tile; it needs final geometry |
| Alan Wake 2, Northlight (Remedy, "How Northlight makes Alan Wake 2 shine") | Mesh shaders; meshlet occlusion culling | "Use everything in a scene as an occluder", at single-pixel precision. The talk slides were not reachable |
| Bevy (open source; virtual geometry 0.14 and 0.16) | Two-pass occlusion over meshlets | The same two-pass design in an open engine. "Culling is the biggest bottleneck." |

**What this changes.** The terrain occluder is the standard step for a CPU buffer (Battlefield's conservative terrain
triangles, and Terrain3D on Godot itself), so it stays first. The sources add two things. First, shadow casters are
a large share of the cost (our measured frame, Haar's 30 to 80% of shadow triangles culled, Cyberpunk below), and our
buffer does not cull them. Second, every GPU-driven engine (Anvil, Nanite, Unity, id, Bevy) settled on two-pass
HZB. That needs a GPU-driven draw path that Godot's raster does not have, so it is a later step and only if measured.

### Shadows of the far side

- **Cyberpunk 2077** (Dybisz, "Shadows Optimizations in Cyberpunk 2077", SIGGRAPH 2021): 4 cascades plus 4 distant
  shadow levels; "the last cascade covers the whole 256 km2 map"; distant maps are refreshed over several frames,
  "every few seconds"; casters whose shadows are hidden from the camera are dropped; per-mesh visibility is baked at
  12 times of day.
- **Haar and Aaltonen**: shadow triangles culled per cascade against reprojected camera depth.
- **Hill and Collin**: shaft culling of casters across the light and camera views.

### Plants and objects at distance

| Engine / source | Method | Lesson for us |
| --- | --- | --- |
| Serious Sam 4, Croteam ("4 Million Acres", GDC 2019) | 128x128 km terrain; trees on a jittered grid about 8 m apart, about 16,000 per km block; far trees as 2-triangle impostors with 8 view directions; "far forest splatted into terrain" beyond the impostors | The closest match to our scale. Three bands: meshes, impostors, forest in the terrain. Distant vistas of 50 to 100 km |
| Horizon Zero Dawn, Decima (van Muijden, GPU-Based Procedural Placement, GDC 2017, slides) | Placement evaluated on the GPU from maps (trees at 1 m, ecotopes at 2 m), "deterministic" and "locally stable" | 100,000+ objects, about 250 µs of average GPU load, about 4 MB of data per km². Our tiles take seconds on CPU; this is the reference if placement must move to the GPU |
| Decima visibility (Horizon Zero Dawn, GCAP 2017) | Static scene in immutable streaming tiles, split into clusters of at least 4K instances; parent/child LOD pair; CPU job plus one compute job per visible cluster | 500 K to 1.5 M potentially visible instances per camera. Batching at query time removed about two thirds of the render work |
| Ghost of Tsushima (summary of the GDC 2021 grass talk) | GPU blades per tile, two LODs morphing into each other; far away "all of the foliage is removed and replaced with an artist's authored texture" | The far band is the ground's colour, as in our grass far bake. Patry's Advances 2021 deck was not reachable |
| Unreal World Partition and HLOD (Epic docs; UEFN streaming page) | Grid cells loaded round streaming sources (example 256 m cells, 768 m loading range); far cells drawn as HLOD built from the lowest LOD | One proxy per far cell; HLODs rebuilt only where the world changed |
| Nanite Foliage, UE 5.7+ (Epic docs, experimental) | Clusters switch to 4x4x4 voxel bricks when that has less error; assemblies of up to 65 k instances | Volume stand-ins for far foliage, which our far cover volume already does. Demo: 500 k tree instances |
| Star Citizen, Star Engine (object container streaming; server meshing Q&A) | Levels built from object containers; the client "only streams entities that are in visible range"; far components skip updates | Streaming by container and range, with simulation frozen far away |
| Activision ("Large Scale Terrain Rendering", Advances 2023) | Terrain quadtree with vertex morphing; virtual texture in 64 m sectors; top mips baked offline | Far terrain needs no streamed layers. Their limit is 16.8 km, below ours |
| Alan Wake 2 | GPU skinning on all foliage (about 300,000 bones a frame); scattering tool | Wind on foliage at scale goes through skinning, which also suits ray tracing |
| id Tech 8 (Doom: The Dark Ages GI, SIGGRAPH 2025) | Not all detail is in the BLASes | Far LOD for the tracer is a separate choice from raster LOD |

**What this changes.** Serious Sam 4 confirms the three bands at our scale, and puts the far band in the terrain.
Horizon adds that placement must be deterministic and locally stable, so a plant keeps its place as it changes band.
World Partition and Decima confirm cells with one proxy per far cell. Not found in any readable source: switch
distances for the impostor and terrain bands (Croteam gives the method, not the metres). Those come from our own
benches.

Not reachable (failed or slides only as video): Patry's Ghost of Tsushima deck, Remedy's GDC 2024 slides, the
Snowdrop/Avatar talks, CryEngine's culling docs, and the HLOD type page. Rockstar has published nothing primary on
RDR2's forests.

## Plan

1. **Terrain as occluder.** The quadtree's coarse nodes publish a conservative occluder mesh: each vertex at the
   lowest ground under its footprint, so it never rises above the real surface (Battlefield; Terrain3D). About
   128 m cells over the world. Raster camera pass only. Rebuilt per node when the node's ground changes.
   **Built (29 Nov, `Landscape3D.terrain_occluder`, on; `occluder_cell_chunks` 2):** cells of 2 chunks, each corner at
   the lowest ground of the chunks within the relief's reach less a margin, cells with holes open, rebuilt at most once
   a second as chunks change. Ring bench (`--occlusion=1 --props=3000`, 4 m ground, basin floor looking north, 640x360):
   frames byte-identical on and off; occluder 24,200 triangles; objects drawn 2,440 to 2,301, primitives 86,820 to
   83,598. Small here because far ground draws as large quadtree nodes whose boxes are rarely all behind a ridge,
   and the props are few: the gain grows with step 3 (small cells behind ridges). Tuning the cell size is open.
2. **Shadows of the far side.** The far ring's casters go into cached distant shadow levels refreshed over several
   frames (Cyberpunk), and casters whose shadows the ring hides are dropped (Cyberpunk; Hill and Collin shafts).
   Measure first: the share of shadow primitives behind the ring from the basin floor.
   **Measured (29 Nov, same ring bench view, sun 35 degrees, occlusion on):** shadow passes draw 4,802 objects and
   155,866 primitives with `directional_shadow_max_distance` 20 km, against 1,701 and 70,412 at 4 km. Past 4 km is
   65% of the shadow objects and 55% of the shadow primitives, more than the whole camera pass (2,301 objects,
   83,598 primitives). Cutting the distance loses the ridges' shadows across the basin, so the fix stays caching:
   the far cascades re-rendered only when the sun or their casters change, or a few frames apart.
   **Built (29 Nov, `rendering/lights_and_shadows/directional_shadow/far_cascades_cached`, on; cascades from
   `far_cascades_from`, 2):** the far cascades kept in two parts, as the fork's cached positional shadows (Unreal's
   virtual shadow map caching splits still and moving casters the same way): still casters drawn into a per-cascade
   layer of the light's own cache only when the cascade's snapped window or the light's direction changes, a still
   caster comes, goes or starts moving, or the camera goes 1% of the cascade's reach; moving casters (moved in the
   last 90 frames, skinned, particles, animated materials) drawn over the copy each frame. Ring bench (220 frames,
   20 moving boxes 4 to 12 km out): frames byte-identical on and off; shadow passes 1,780 to 542 objects, 187,194
   to 85,636 primitives, 1,285 to 382 draw calls. Forward+ only; renderers without it now get every caster in one
   set (the Mobile renderer was dropping moving casters from cached positional shadows).
   **Hidden casters (30 Nov, `directional_shadow/cull_hidden_casters`, on).** Sources: Bittner, Mattausch,
   Silvennoinen and Wimmer 2011 ("Shadow Caster Culling for Efficient Shadow Mapping", I3D) build a receiver mask
   in light space from what the camera sees and draw a caster only if its light-space footprint meets a receiver
   deeper than it; four variants (receiver boxes, receiver geometry, both, per pixel), 3 to 10 times faster shadow
   passes in city scenes, little gain where one big ground receiver fills the mask. Hill and Collin cull the same
   casters with shafts. Unreal's virtual shadow maps get the effect from page marking instead (only pages a visible
   pixel needs are drawn), which needs virtual shadow maps. Built: the receiver boxes variant on the CPU after the
   camera culling. The instances the camera keeps (after the occlusion buffer) are drawn into a 64 x 64 grid over
   each cascade's light view holding the deepest receiver point per texel, only for the cascades whose view depths
   they reach (with the split before, which blends in), each grown by the soft shadows' blocker search and a texel.
   A caster stays if some texel under its light-space box holds a receiver deeper than its nearest point. Exact by
   construction: every shaded pixel lies in a visible box within the cascade's depths. Not for the cascades kept
   between frames (`far_cascades_cached`, `far_cascades_every_other_frame`), nor with volumetric fog, which reads
   shadows along view rays. Shaders that read the sun's shadow away from their own mesh (water's `sun_visibility`
   below the surface) rely on the ground under them being drawn; a mesh that samples farther should grow its AABB.
   HLOD town bench (`--casters --ground-tiles=128`, HLOD and occluders on, frames byte-identical on and off):

   | camera | shadow objects off / on | shadow primitives off / on | CPU ms off / on |
   |---|---|---|---|
   | street, 300 m  | 3,711 / 2,077 | 0.88 M / 0.50 M | 6.8 / 4.7  |
   | street, 1 km   | 4,476 / 2,947 | 1.20 M / 0.81 M | 11.0 / 10.1 |
   | 40 m up, 200 m | 3,418 / 3,260 | 0.83 M / 0.82 M | 9.5 / 9.6  |
   | 40 m up, 1 km  | 4,476 / 3,929 | 1.20 M / 1.07 M | 17.0 / 14.4 |

   The gain is where the occluders hide the receivers; from above, with the ground in view, little goes.
3. **Instances small enough to cull.** Foliage tiles, rock zones and object cells split per cell, so no merged
   multimesh spans a ridge (Decima clusters; Witcher 3 chunks).
   **Audit (29 Nov): already so, nothing to build.** Raster instances are per cell everywhere that places: plants per
   32 m tile and species (`VegetationField3D.tile_size`), its impostor and near cells inside that, grass per 8 m tile,
   rocks per layer cell (2 to 8 m detail, 32 m scree, river and shore, 128 m tors, coast and the rest), the ground per
   quadtree node or batch (Mountains). Only the path tracer merges rock cells (`rt_instanced_cells`), and it is not
   culled by the occlusion buffer. A ridge km wide covers whole 128 m cells, so the occluder of step 1 can drop
   them as they are.
4. **Three plant bands** (Serious Sam 4). Near: today's tiles. Mid: impostor clusters per 128 m cell, placed by the
   same rules and seeds, so placement is locally stable (Horizon). Far: forest canopy in the terrain (height and
   colour from the stand map). Switch distances from benches.
   **What exists (29 Nov):** near and mid are built: streamed plants with a thinned tail to `far_reach` (3) times
   their range, impostor cells, `far_volume` (voxel leaf shells per tile to 2 km), `far_shell` (one draped cover
   surface to 5 km: 2 m cells to 400 m, 8 m to 1.6 km, 32 m past it); trees carry their own far forms. The gap at
   ring scale is past 5 km, the far side of a 44 km bowl: there only the ground's far colour is left. That band is
   the ground material's (canopy height and colour from the stand map, Serious Sam 4's terrain forest), which the
   Mountains thread owns as its texturing at range (item 6), so it is built with that thread, not apart from it.
5. **Cells and HLOD** (World Partition; Star Engine containers). Rocks' far tier and props in the same 128 m cells,
   one proxy per far cell, cached in the world cache and rebuilt only where inputs change.
   **Built:** HLOD3D (hlod.md, 29-30 Nov) for the proxies; WorldPartition3D (world-partition.md, 6 Dec) streams the
   placed originals by cell on workers, each cell's reach taken from the switch distance of its proxies.
6. **Later, only if measured:** GPU placement (Horizon), and two-pass HZB over a GPU-driven draw path (Anvil, Nanite,
   Unity, id, Bevy).

Tests: the mountain_ring bench from the basin floor, from a pass and flying at 200 m/s. Frames with occlusion on and
off must match byte for byte at 1920x1080 with `--fixed-fps`. Report draws, primitives (camera and shadow), CPU
cull time, memory, the worst frame and placement per frame. Near-field frames must match today's.

## Canopy map (contract, 30 Nov)

For whatever draws the ground past the trees' own far forms (past 5 km on a ring world: Mountains' texturing at
range, Serious Sam 4's terrain forest). `VegetationField3D.canopy_map_enabled` (on), `canopy_cell` (32 m; grown so
the map stays within 2048 cells a side: a 56 km world gets 1,750).

- **Globals:** `terrain_canopy_map` (RGBA8, linear): R closure 0..1, G canopy top over the ground / 64 m, B conifer
  share of the crowns seen from above, A leaves on (0 bare, 1 full crop). `terrain_canopy_color` (RGBA8): rgb sRGB the
  crowns seen from above, a closure. `terrain_canopy_rect` (x, z, width, depth in metres; width 0: no map). Declared
  with the terrain material's globals, so shaders compile before a field publishes.
- **Script:** `get_canopy_at(position)` gives closure, height, conifer, leaves and color (linear);
  `get_canopy_texture()`, `get_canopy_color_texture()`, `get_canopy_rect()`.
- **How:** the crowned species over the field's own rules and masks, in placement order: each species' crowns as
  their mean shade over its own Poisson pattern (k, the cover map's table), a species with a shade or conifer rule
  (a stand's later trees, understory, saplings) taking the crowns before it as its shade, as placement does.
  Closure by Beer's law over the layers from the tallest down, so colour, conifer share and leaves are the view from
  above (understory only in the gaps). Top height is forestry's dominant height: the tallest crowns until they close
  half the ground. A species' height is its first mesh's top at its mean scale (without meshes the meta
  `canopy_height`, else 4.5 crown radii).
- **Season:** each species' leaves (`TreeGenerator.get_leaf_season`: leaf out, autumn, fall) and colour read from
  `WorldWeather.season_at` at heights 100 m apart and blended by each cell's ground height, so high slopes turn and
  go bare on their own dates. Coloured again when the season's day changes (checked every 5 s); the crowns' k stays.
- **Not yet:** stand age and disturbances (WorldStand) do not thin it; a burn changes it only when the field
  rebuilds.

## Sources

- Hill and Collin 2011, https://blog.selfshadow.com/publications/practical-visibility/
- Haar and Aaltonen 2015, https://advances.realtimerendering.com/s2015/aaltonenhaar_siggraph2015_combined_final_footer_220dpi.pdf
- Karis 2021, https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf
- Godot occlusion culling, https://docs.godotengine.org/en/stable/tutorials/3d/occlusion_culling.html
- Terrain3D occlusion, https://terrain3d.readthedocs.io/en/latest/docs/occlusion_culling.html
- Intel software occlusion culling, https://www.intel.com/content/www/us/en/develop/articles/software-occlusion-culling.html
- ezEngine occlusion culling, https://github.com/ezEngine/docs-src/blob/main/pages/docs/performance/occlusion-culling.md
- Coverage buffer write-up, https://www.gamedev.net/tutorials/programming/graphics/coverage-buffer-as-main-occlusion-culling-technique-r4103/
- Unity HDRP GPU occlusion culling, https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/gpu-culling.html
- id Tech 7, https://advances.realtimerendering.com/s2020/RenderingDoomEternal.pdf ; id Tech 8, https://www.advances.realtimerendering.com/s2025/content/SOUSA_SIGGRAPH_2025_Final.pdf
- Witcher 3 with Umbra 3, https://www.slideshare.net/slideshow/solving-visibility-and-streaming-in-the-witcher-3-wild-hunt-with-umbra-3/33122448
- Remedy Northlight, https://remedygames.com/article/how-northlight-makes-alan-wake-2-shine
- Bevy virtual geometry, https://jms55.github.io/posts/2024-06-09-virtual-geometry-bevy-0-14 ; https://jms55.github.io/posts/2025-03-27-virtual-geometry-bevy-0-16
- Bittner, Mattausch, Silvennoinen and Wimmer 2011, Shadow Caster Culling for Efficient Shadow Mapping, https://www.cg.tuwien.ac.at/research/publications/2011/bittner-2011-scc/
- Unreal virtual shadow maps, https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine
- Cyberpunk 2077 shadows, https://history.siggraph.org/wp-content/uploads/2022/06/2021-Talks-Dybisz_Shadows-Optimizations-in-Cyberpunk-2077.pdf
- Serious Sam 4, https://gpuopen.com/gdc-presentations/2019/gdc-2019-agtd2-4-million-acres-serious-sam-4.pdf
- Horizon Zero Dawn placement, https://www.slideshare.net/slideshow/gpubased-procedural-placement-in-horizon-zero-dawn/72897079
- Decima visibility, https://www.guerrilla-games.com/media/News/Files/GCAP2017_DecimaVisibility.pdf
- Ghost of Tsushima grass (summary thread), https://threadreaderapp.com/thread/1688939411575119872
- World Partition, https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine ; streaming and HLODs, https://dev.epicgames.com/documentation/en-us/uefn/streaming-and-hlods-in-unreal-editor-for-fortnite
- Nanite Foliage, https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage
- Star Citizen, https://starcitizen.tools/Object_Container_Streaming ; https://api.star-citizen.wiki/comm-links/18397
- Activision terrain, https://advances.realtimerendering.com/s2023/Etienne%28ATVI%29-Large%20Scale%20Terrain%20Rendering%20with%20notes%20%28Advances%202023%29.pdf
