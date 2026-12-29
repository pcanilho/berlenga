# Shadow caching: still casters drawn once, cascades that scroll

Goal (optimisation roadmap, 6 Dec 2026): the sun's cascades and the lamps' shadows draw only what changed. Raster
only: path tracing never draws shadow maps. No visual loss: the cached shadow must match drawing every caster
every frame to within what the shadow map itself resolves.

## What the fork already had

- **Lamps** (Oct 2026, 39310d43, c2e6028b): a positional light's still casters are drawn into a copy of their own
  only when they change; what moves is drawn over a copy of it each time; far lamps redraw their movers every 2nd to
  4th frame.
- **Far sun cascades** (29 Nov, 0b07aaef, `far_cascades_cached`): cascades from `far_cascades_from` (2) kept the same
  way, but the whole still part is drawn again whenever the cascade's window moves, the light turns at all, or the
  camera goes 1% of the cascade's reach.
- **Shadow caster culling** (Bittner et al. 2011, `cull_hidden_casters`): casters whose shadows only fall where the
  camera sees nothing are left out of the cascades drawn for this frame alone.

What was left: the near cascades (0 and 1) redraw every caster every frame, and any camera move or sun turn throws
the whole still part of the far ones away. With `SkyClock` advancing time, the light turns every frame, so nothing
stayed cached.

## Established techniques

- **Unreal Engine 5, Virtual Shadow Maps** ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine)):
  shadow maps split into 128x128 pages, cached between frames; a page is invalidated only by a caster moving, coming
  or going inside it, or by the light moving. Two depths are kept, one for static geometry and one for dynamic, so
  a moving caster never forces the static part to redraw ("static separation"). Materials that move vertices
  (World Position Offset, i.e. wind) and skinned meshes count as dynamic every frame. Any light rotation
  invalidates every page.
- **Fortnite Chapter 4** ([tech blog](https://www.unrealengine.com/en-US/tech-blog/virtual-shadow-maps-in-fortnite-battle-royale-chapter-4)):
  with a continuously turning sun "we must at least reproject the cache data from one frame to the next"; they gave
  up caching the sun. Animated foliage was the main source of invalidation.
- **Insomniac, CSM Scrolling** (Acton, SIGGRAPH 2012 Advances, [slides](https://advances.realtimerendering.com/s2012/insomniac/Acton-CSM_Scrolling(Siggraph2012).pdf)):
  static geometry (unmoved for a while) in a cached cascade map; when the camera moves, the map is shifted by the
  texel offset and only the newly exposed edge is drawn, with the static casters overlapping that slab; dynamic
  geometry drawn over a copy every frame. About 70% of static geometry skipped.
- **Cyberpunk 2077** (Dybisz, SIGGRAPH 2021 Talks, [slides](https://history.siggraph.org/wp-content/uploads/2022/06/2021-Talks-Dybisz_Shadows-Optimizations-in-Cyberpunk-2077.pdf)):
  local light maps split into static and dynamic slices with a per-frame refresh budget; distant sun levels
  refreshed every few seconds.
- **Unity HDRP cached shadows** ([shadow update mode](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@12.1/manual/shadow-update-mode.html)):
  a cached light redraws only when it turns past `cachedShadowAngleUpdateThreshold` or moves past a translation
  threshold.

### Newest work (2024-2026)

- **Unreal Engine 5.6** (June 2025; [performance notes](https://tomlooman.com/unreal-engine-5-6-performance-highlights/)):
  receiver masks for the sun's clipmaps together with caching (`r.Shadow.Virtual.UseReceiverMaskDirectional`): the
  dynamic pages are drawn only where a visible receiver samples them and are not cached, while the static pages stay
  fully cached; dynamic geometry no longer queues invalidations under the mask. Per-instance deforming state is
  tracked so an instance invalidates its pages when it starts or stops deforming. Static separation can no longer be
  turned off. **5.7** (Nov 2025) turns the directional receiver mask on by default; in 2026 Epic tracked a regression
  (UE-380433, [thread](https://forums.unrealengine.com/t/vsm-r-shadow-virtual-usereceivermaskdirectional-breaks-cache-behavior-overrides/2729511))
  where meshes in a clipmap level's guard band were cached as dynamic. 5.8 (Sept 2026) adds a dynamic-resolution
  throttle for shadow depth cost and replaces the Cached Page view with a Shadow Caster view for finding what
  invalidates ([thread](https://forums.unrealengine.com/t/vsm-cached-page-mode-in-5-8/2843727)).
  This is the split the fork takes: the still layer cached whole, the moving part culled to the receivers the camera
  sees (Bittner et al. 2011, already in the fork as `cull_hidden_casters`) and drawn each frame.
- **Shipped 2025 titles:** Assassin's Creed Shadows (GDC 2025, SIGGRAPH 2025 Advances) moved its lighting to ray
  tracing and published nothing on raster cascade caching; Guild Wars 2: Visions of Eternity (Oct 2025) widened its
  cascades without caching. Nothing newer replaces scrolling plus page invalidation for raster sun shadows.

## What the fork builds

1. **Every cascade cached** (`near_cascades_cached`, on): the near cascades get the same two parts as the far ones.
   Still casters in a per-cascade layer of the light's own cache; moving casters (moved in the last 90 frames,
   skinned, particles, or a material whose vertices animate with `TIME`, so all swaying plants and grass) drawn over
   a copy of it every frame, culled to the receivers the camera sees (shadow caster culling now applies to the moving
   part of a cached cascade too).
2. **Scrolling, paged still part** (Insomniac scrolling plus Unreal's per-page invalidation): the cascade window is
   already snapped to whole texels, so a camera move shifts it by whole texels. The still layer is copied across by
   that shift (within the layer, through one scratch texture per light: see Memory below) and only the 128x128-texel
   pages that are newly exposed or whose still casters changed are drawn again, each run of pages as one rectangle
   with a projection of its own and only the casters over it. A page's still casters are summed into a signature
   (instance, its update version), so a caster that moves, comes, goes, changes mesh or material, or swaps by
   visibility range redraws exactly the pages it covers. More than half the pages dirty, or more than 8 rectangles:
   the whole layer is drawn.
3. **Depth held on a grid**: the cascade's near plane used to follow the camera continuously along the light,
   which changes every stored depth. Cached cascades snap it up to quarter-range steps and widen the range by one
   step (the depth bias keeps the old range, so the bias in metres is unchanged); crossing a step redraws the layer.
4. **Sun turn held under a third of a texel** (HDRP's angle threshold, sized so it cannot show): a cached cascade
   keeps the light direction it was drawn with until the light has turned far enough that a caster's shadow at the
   far end of the cascade's depth range would move 0.35 texel (`angle = 0.35 x texel / depth range`, tested on the
   cross product's length: the cosine of so small an angle rounds to 1 in float). Shading uses the true direction
   every frame; only the shadow map's direction lags. 0.5 texel measured 44 dB on the worst crop with a day passing
   in about 1.5 h; 0.35 sits at the image floor (47 dB, the same as with no hold).
5. **Mesh LOD by texel** in the cached layers: the casters drawn there take their LOD from the cascade's texel size
   only (`shadow_texel_lod`'s floor, Nanite's rule for virtual shadow map pages), never from the camera's distance,
   so a page drawn a while ago is as fine as one drawn now. This is never coarser than before.

Settings: `rendering/lights_and_shadows/directional_shadow/near_cascades_cached` (on), `cached_sun_turn_texels`
(0.35; 0 redraws on any turn). Forward+ only, as before.

## Checks

- Cloud: `docs/bench/shadow_cache` (3000 still boxes and columns, 400 swaying plants, 20 sliding boxes, a walking and
  turning camera, a turning sun), movie frames with `--cached=1` and `--cached=0` compared through
  `tools/perf_gate.py`'s tile test (every 256 px crop at or above 45 dB) and at 100% crop; shadow pass object,
  primitive and draw counts. The landscape bench takes `--shadow-cache=0|1`.
- PC: frame times with `--gpu-profile` before and after, through `perf_gate.py`.

## Results (cloud, 6 Dec 2026)

- Paged and scrolled layers are byte-identical to the same layers drawn whole every frame (the whole-layer
  path is the reference for the page logic).
- Against the uncached cascades, worst 256 px tile over frames 100-239: 47.3 dB with the sun turning 0.002 degrees
  a frame (a day in about 1.5 h at 30 fps), 46.1 dB at the real sun's rate, 46.6 dB with 2 cascades, 53.0 dB with
  one. What differs is the shadow edge's texel phase: the cascade size is rounded up to a 1/16384 step (under an
  eighth of a texel), and the light direction lags by up to 0.35 texel.
- Shadow pass, means after frame 100 (4 cascades): objects 4,059 to 1,573 (fast sun) and 4,048 to 998 (real sun);
  primitives 1.86 M to 1.20 M and 1.04 M; draw calls 77 to 60 and 55. 2 cascades: 3,106 to 1,359 objects; one:
  3,063 to 1,323.
- Bugs met on the way, for whoever extends this: a sub-rectangle's projection must be the cascade's own projection
  rescaled in clip space (`to_rect * light_projection`), since the light's range is not the cascade's depth range;
  and the hold test must use the sine (cross product), since a cosine this close to 1 is 1 in float.
- Staggered sun-turn redraws (`cached_sun_turn_staggered`, on): all cascades' holds are about the same angle, so
  they used to follow the light in the same frame. Now, while none has to, the one furthest past half its hold
  follows it early. Sun turning 0.002 degrees a frame: shadow objects p95 4,357 to 3,516 and max 4,377 to 3,564,
  mean 1,573 to 1,729; at the real sun's rate the max stays about 3,500 (one far cascade drawn whole). Worst tile
  46.1 dB. The PC decides whether the higher mean costs more than the lower peaks save.
- Spread rebuild (`cached_sun_turn_spread_frames`, 4): a cascade about to follow the light keeps its layer while
  the new one is drawn into another texture of the light's pool in bands of page rows (each band about an even share of the casters
  left to draw), then takes over with its page signatures, so pages that changed meanwhile are drawn again then.
  The light's turn per frame is measured; a build starts so it ends as the old layer's hold runs out, aimed at the
  direction half a hold past that, so the new layer leads by half a hold when it takes over and lasts one and a
  half. A build is dropped if the old layer would lag past twice its hold, or the window's size, depth step or
  light changes. Several cascades may build at once; one starts per frame. Bench, 4 cascades: sun 0.002 degrees a
  frame, objects p95 3,516 to 2,492 and max 3,564 to 2,560; real sun rate, max 3,483 to 1,589; means within 3%.
  Worst tile 45.6 and 45.4 dB (the lag is bounded by the hold either way; which frames are shot moves it between
  45 and 47 dB). A depth step change (the camera moving a quarter range along the light) still redraws a cascade whole.
- Depth slack (`cached_depth_slack_steps`, 5): the cascade's depth range reaches five quarter ranges past what
  its receivers need instead of one, a new near plane is set mid-slack, and the near plane last used is kept while
  it still holds the receivers, so the camera can travel about two quarter ranges either way along the light before
  the layer is drawn again. Costs depth precision (range 2.25x the receivers' instead of 1.25x; the bias keeps its
  world size). Bench: shadow draw calls 55.8 to 43.7 (real sun rate) and 80.7 to 62.5 (fast sun), objects and worst
  tiles unchanged; a still sun's frames differ from slack 1 only at 75 dB and up.
- Newest sources weighed (6 Dec): Indiana Jones and the Great Circle (REAC 2025) updates dynamic sun shadows every
  third frame (not taken: moving shadows would lag, a visible loss) and spreads static cache updates over up to 30
  frames (taken: the spread rebuild above). UE 5.7
  turns VSM receiver masks on by default; here `cull_hidden_casters` already masks the moving casters of cached
  cascades (the still layer cannot be masked, since it serves later views).
- Tried and dropped: culling a cached cascade's casters by its whole window instead of the slice (fewer page
  changes, but under 3% fewer objects and 4 dB lower on the worst tile).

## Swaying casters with a declared bound (7 Dec 2026)

Wind-swayed grass reads TIME, so it counted as moving and was redrawn every frame in every cascade it reached:
the meadow's sun shadows stayed about 12 ms with caching on. UE5 meets the same case in Virtual Shadow Maps
(foliage with World Position Offset invalidates its pages each frame) and answers it with a WPO disable distance,
past which foliage stops swaying and caches; that changes the picture. Here the material declares its bound
instead (`vertex_motion_bound`, metres from rest; the plants side gives `get_bend_bounds(wind).offset`): between
two frames a vertex moves at most twice the bound, so where that is under half a texel (texel > 4 x bound) the
cached shadow differs from a redrawn one by less than the map resolves, and that cascade keeps it. Nearer
cascades, with smaller texels, still draw it each frame. Pressing (trample, snow, ruts rewrite a state texture
the material reads) calls `bump_motion_version` per changed tile instance, which redraws only the pages that
instance covers; instance shader parameters bump the version too (they may shape the vertex). Off switch
`cached_motion_bound`. Bench: `--sway=M --motion-bound=1`.
Cloud result (bench defaults, 4 cascades, plants sway 0.02 m, 240 frames, means after frame 100): shadow objects
1,730 -> 1,161, primitives 1.23 M -> 0.50 M (uncached 4,059 / 1.86 M). Worst 256 px tile against uncached 45.6 dB
with and without the bound (the turning sun's margin, unchanged); bound against no bound 61.5 dB.

## Rigged trees: a bound from their bone poses (15 Dec 2026)

TreeWind3D trees sway by their bones: it rewrites their MultiMesh records (bones_per_instance records per tree) every
frame they are solved, which marked them changed, so every cascade redrew them every frame whatever their texel. UE 5.7
bounds skinned Nanite foliage from its skinning matrices rather than a worst-case World Position Offset
(https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage); the same here. TreeGenerator stores
each bone's reach (`tree_bone_reach`: the furthest vertex skinned to it, from its pivot). For a solved pose a vertex
v of bone b moves |P_b v - v| <= |P_b c - c| + |M_b - I| |v - c| with c the pivot, |M - I| the spectral norm
(sqrt(3 - trace) for a rotation); blended vertices move no more than their largest bone. TreeWind3D adds the leaf
flutter's most (0.32 x flutter_size x flutter_amount), takes the largest tree per MultiMesh and publishes it as
`vertex_motion_bound` through `VegetationMotionBound::settle()`. The scene cull then treats record writes on a
MultiMesh with instance bones and a bound as sway (no version bump, no moved frame), so `_shadow_caster_moving()`
keeps it in cascades whose texel is over four times the bound. Snapped, flattened or thrown trees are damage, not
sway: left out of the bound, they bump the instance once. The GPU cull grows the trees' boxes by the same bound.
Checked by CPU skinning the solved records (hazel, oak, birch at 10 and 22 m/s): the move is 0.49-0.98 of the
published bound, mean 0.8. Shadow bench `--rigged=320` (hazels in 16 MultiMeshes over 1.6 km, 2 km shadow
distance, lavapipe, 160 frames): shadow primitives 62.1 M -> 44.5 M, draw calls 301 -> 222; frame 150 byte-identical
with and without the bound (55.5 dB against uncached, the cache's usual sampling). Shadow objects p95 rose (680 ->
1,191): a bound stepping up redraws the pages its cell covers. Large crowns keep large bounds (an oak's pose moves
4-9 m from rest at 10 m/s), so they stay moving casters except in the coarsest cascades.

## Near cascades on grass: different sampling, not a loss (7 Dec 2026)

On the grass bench (dense sub-texel blades, static sun and camera), cached near cascades against uncached give a
worst 256 px tile of 45.2 dB: sparse speckle on near blade edges. Ruled out: depth slack (45.3 at 1 step) and
16-bit depth (45.3 with 32-bit). The cause is the texel grid. A cached cascade's window has a quantized size and
whole-unit origin, so its texel phase differs slightly from the camera-fit uncached window. Sub-texel blades then
alias differently. Clipmap shadow systems make the same choice for the same reason. UE5 Virtual Shadow Maps use
fixed power-of-two clipmap levels
(https://dev.epicgames.com/documentation/unreal-engine/virtual-shadow-maps-in-unreal-engine), as do Blender EEVEE
Next's sun clipmaps (https://developer.blender.org/docs/features/eevee/modules/shadow/) and Stratus SVSM, which
doubles each ring's extent and shifts its origin with the camera
(https://ktstephano.github.io/rendering/stratusgfx/svsm). None of them reproduces a camera-fit cascade's texels.
Judged against a ground truth (the same frames with 16384 px, 32-bit shadows, uncached), every variant scores the
same worst tile: uncached 31.82 dB, cached 31.84, cached with the plants' shadow LODs 31.84, far cascades only
31.82. The cache adds no error; against uncached, the tile test is measuring two equally valid samplings of
sub-texel geometry. For scenes like this, the gate should compare against a high-resolution reference.

## Meadow on the 4090: what is left in the cascades (8 Dec 2026)

Nsight on the integration build 40c39c52 (bamboo meadow, wind 7 m/s, 1440p at 0.75; PR 448, the plants' motion
bounds and shadow blade LODs all in and on): the four cascades take 9.1 ms (3.28, 3.46, 1.85, 0.52) over 5,787
draws, 37-44% SM, warps absent 81-85%. The GPU waits on submission and vertex work, not on pixels. The cache
works: each cascade shows its layer copy, about 0.018 ms. There is little left to cache, because almost every
caster here sways (bamboo, grass, plants) and sways too far to count as still (see above).
What the newest sources do about non-cacheable casters:
- Fewer passes per caster. UE5's non-Nanite VSM path draws instances once into all the pages and clipmap levels
  that need them, and filters small objects out of coarse pages; Fortnite's VSM write-up names "needless vertex
  processing" as the non-Nanite cost
  (https://www.unrealengine.com/tech-blog/virtual-shadow-maps-in-fortnite-battle-royale-chapter-4). EEVEE Next
  first drew one instance per tile with viewport and layer indices, then went to one view per LOD to cut
  instances (https://projects.blender.org/blender/blender/pulls/110979). Here that means one GPU-culled indirect
  draw per batch for all four cascades: each cascade's cull appends to one buffer, and the vertex shader routes
  each instance to its cascade's viewport (Vulkan multiViewport, already enabled, plus shaderOutputViewportIndex).
  Draws fall by up to 4x and the shadow pass becomes one render pass, not four.
- Small-caster filtering per cascade, as in UE (the coarse-page small-object filter; CSM r.Shadow.RadiusThreshold):
  a caster whose bounds cover under about a texel in a cascade is dropped there. This changes the picture
  slightly, so it is judged with perf_gate --ref against the 16384 px reference.
- Cheaper sway in the shadow pass. Fortnite made World Position Offset "as cheap as possible", mostly precomputed.
  The plants' instance state (PR 441 step 1) already computes wind once per plant per frame; what remains is the
  vertex shader's own cost, which belongs to the plants owner.

### Single-pass cascades: design draft (8 Dec)
- Scope: only the per-frame part, the casters drawn over the cascades each frame (moving, swaying, and
  everything when a cascade is not cached). Still-layer page redraws stay one pass per cascade, since they are
  few.
- Order: copy every cascade's cached layer into the atlas first, then run one render pass over the whole atlas.
- Routing without multi-viewport: the RD builds pipelines with one viewport, and
  shaderOutputViewportIndex/Layer is not enabled. So each instance carries its cascade index. The vertex shader
  takes that cascade's view-projection from the scene UBO (four matrices), then applies the clip-space scale and
  offset of its atlas rectangle (the same `to_rect` as the cached pages). Four gl_ClipDistance planes clip it to
  the rectangle. Clip distances are core Vulkan (shaderClipDistance), lavapipe included. This is the atlas form
  of EEVEE Next's first approach (one view per tile, clipped).
- Culling: each cascade's GPU cull (PR 441's per-view MultiMesh cull, on the plants' merged 32 m raster blocks)
  appends to one indirect record per batch, with the cascade index per record. One indirect draw then covers
  all four cascades. CPU-listed meshes get one element per (surface, cascade) sorted together, so the draw
  count follows the materials, not the cascades.
- Per-cascade state that differs: depth bias and normal bias (pushed per instance from the cascade), pancaking
  (per cascade z), and LOD (each cascade's own texel LOD, chosen in the cull).
- Proof: byte-identical atlas against four passes with the cache off and on (rt_memory-style identity on the
  shadow_cache bench), then the meadow PC job (draws and ms per cascade).

### Single-pass cascades: built (8 Dec)
- Setting `rendering/lights_and_shadows/directional_shadow/single_pass_cascades` (on). A light's cached cascades
  copy their layers in first, then draw what moves in one render pass over their atlas region.
- The cascades' scene data sit in a ShadowViews storage buffer (set 1 binding 49, std140: four clip rectangles,
  then one SceneData per cascade). Instance flags bits 0-1 carry the cascade; bit 16 says a culled MultiMesh
  record takes it from its entry in the cull's list (bits 22-23). Spec constant bit 16 of packed_1.
- Depth bias, normal bias and pancaking come from each cascade's own scene data, LOD from each cascade's list, so
  nothing per cascade is lost.
- Cross-cascade instancing: the same surface at the same LOD in several cascades is one instanced draw; MultiMesh
  and cluster draws keep their own until the multi-view cull jobs land. A/B env BERLENGA_SHADOW_VIEW_MERGE=0.
- Cloud proof (shadow_cache bench, cached, sun turning 0.05 deg a frame, 170 frames): off, on, and on without
  merging are byte-identical; shadow draw calls 57.9 -> 45.3 a frame (-22%). Render passes per light 4 -> 1.
- Next: the multi-view MultiMesh cull jobs (one job, several cascades, records tagged per view), then the meadow
  on the 4090.
- Multi-view MultiMesh jobs (on the plants' cull layout, PR 441): a culled MultiMesh in several cascades of a
  merged pass is one cull job whose JobViews are the cascades (one a MultiMesh is not in rejects every record), one
  indirect draw per LOD band for all of them; each record's cascade is in its list entry. Each view keeps the
  bands its own job would have (JobView pads clamp the band), so LODs are unchanged. Cluster draws are skipped for
  such jobs (their lists interleave views). A/B env BERLENGA_SHADOW_VIEW_JOBS=0.
- Grass bench (meadow, cached, 150 frames, lavapipe): jobs on and off are byte-identical to each other; against
  separate passes about 70-230 pixels of 518,400 differ by at most 16/255, worst 256 px tile 66 dB (gate 45), and
  two runs of separate passes are byte-identical, so it is not run-to-run noise. Thin blades' edges land on
  samples a hair differently once each cascade's projection is mapped into its rectangle of the region (the same
  to_rect the cached pages use); a large-mesh scene (shadow_cache bench) shows no such pixel.

## Single-pass lamps: every lamp's moving casters in one pass (23 Dec)
- Why: in a scene where everything near the lamps moves (a train car with a city sliding past, 40 lamps), the caching
  above keeps little, and each lamp face redraws its movers. Counted in one such scene: 7,260 shadow draws a frame in
  48 passes, but only about 1,340 different ones (mesh, detail level and material). The rest is the same mesh drawn
  again for another face. On an RTX 4090 the frame waited for the processor, not for the GPU.
- Technique: the single-pass cascades above, for lamps. Wicked Engine calls it
  [shadow batching](https://www.patreon.com/wickedengine/posts/shadow-batching-169815403) (September 2026): lights
  packed into one pass, one instanced draw per mesh for all the views that see it, up to 16 viewports at a time; the
  gain it reports is recording time. We clip to a rectangle in the vertex shader instead of picking a viewport, so a
  pass holds up to 128 faces. Unreal splits the recording over threads (parallel mesh draw passes), and Cyberpunk 2077
  gives local shadows a fixed budget of updates a frame (Dybisz, SIGGRAPH 2021). Those spread or delay the same draws;
  this removes the repeats first, and nothing is drawn late.
- Setting `rendering/lights_and_shadows/positional_shadow/single_pass_lamps` (on, Forward+, can change while running).
- What a pass holds: the moving casters of every spot face of one atlas, or of every cube face of the frame's omnis.
  Kept layers are copied in first. Faces without one are cleared by a pass that draws nothing.
- Each object's instance data is written once a pass. A draw's instances are records of 32 bits (binding 48): the
  object's index in 24 bits, its face in 8. ShadowViews (binding 49) holds the faces' rectangles and scene data, so
  bias, range and paraboloid flags stay each lamp's own.
- Cube faces are drawn into one shared 2D depth texture, then copied to each lamp's cube. The step from cube to atlas
  is unchanged.
- The sort key's depth layer is left out of shadow lists (its place says whether the shadow is double-sided, which
  must not join a one-sided copy; it did before, and the shadow flickered: bench kinds quad,double, 32 dB): a shadow map keeps the nearest depth in any order, and the layer
  kept the same mesh from joining across faces. The sun gains too: 36.3 -> 12.6 draws a frame in the shadow_cache bench
  (cached, sun turning 0.05 deg a frame, 150 frames), pictures byte-identical.
- Meshes drawn by their clusters join too. Every copy keeps its own cull job (its transform, its face's planes and its
  detail), so the triangles drawn are the same. The jobs of a joined draw follow each other and write into one command
  range with one count: one cull dispatch over copies x clusters, one fill, one indirect draw. A command's first
  instance is its copy's place in the draw, which leads to its record. This is Nanite's multi-view culling (Karis, SIGGRAPH
  2021: all shadow views in one chain of dispatches) with our draw per mesh and material instead of one for all.
- Drawn as before, per face but inside the same pass: MultiMeshes, particles, assembly parts and diced surfaces.
  Streamed pages keep their own pass per face. Dual paraboloid omnis are not merged.
- Counters: `BERLENGA_FRAME_CPU_STATS` prints FRAME_CPU_SHADOWS, with the time of listing, sorting, instance data,
  uniform sets and recording, and the passes, elements and draws.

| Same scene, cloud, draws not sent to the driver | One pass per face | One pass | Clusters joined too |
|---|---|---|---|
| Passes a frame | 45 | 9 | 9 |
| Draws a frame | 6,970 | 2,960 | 2,430 |
| List, sort, instance data, sets, record (ms) | 8.8 | 6.0 | 5.0 |

- The first two columns share a launch; the third is a later one of the same scene.
- The driver's own work per draw is not in that table, so the saving on a real GPU should be larger. Not timed there yet: watch
  the GPU time of the shadow passes too, since the lists no longer go front to back.
- Memory: the cubes' shared texture grows to what a frame needs, 64 MB at most, and does not shrink.
- Picture: `docs/bench/lamp_passes` renders off, on, off, on in one launch with ten kinds of caster under spot, omni,
  reversed-cull and moving lamps. Off and on each repeat byte
  for byte. Between them at most 86 of 1.5 million colour values differ by more than 2 of 255 (75 dB, worst kind: many
  small MultiMesh pieces): edges land on samples a hair differently once a face's projection is mapped into its
  rectangle, as with the cascades. No Vulkan validation errors.

## Memory: a pool per light (14 Dec)

The first version made three full-size textures for each of the light's four cascade slots the moment a sun was
cached (12 layers, 96 MB a sun with a 4096 atlas and 16-bit depth, 384 MB with 8192), whatever the light's split count,
so a cascade could scroll from one texture into a second while a third was made ahead. What is needed is less, and is
what Unreal's virtual shadow maps do with one physical page pool sized to the pages in use (Epic, "Virtual Shadow
Maps", UE 5 docs: r.Shadow.Virtual.MaxPhysicalPages; cached static pages live in that same pool) rather than a fixed
set per map:

- One pool of single textures per light (8 slots), each made the first time it is drawn into. The scene cull hands
  them out: a cached cascade holds one; a layer being made ahead for a turned light takes the first slot nobody
  holds, and the old one is free again once it takes over.
- A scroll stays within the cascade's texture: what both windows share goes to one scratch texture per light and
  back, moved (a copy's source and destination may not overlap in one image), the two copies Insomniac's CSM
  scrolling made per cascade (Acton, SIGGRAPH 2012 Advances), so the second texture per cascade is gone.
- Bench (shadow_cache, lavapipe, 4096 atlas): every shot byte-identical to the three-texture version (sun 0.008 and
  0.002 degrees a frame, 4 cascades; 0.008 with 2). Textures made: 4 cascades 12 to 8 (fast sun) and 9 (real
  rate: up to four cascades make a layer ahead at once, one starting per frame); 2 cascades 12 to 2. RD total
  163.8 to 131.8 / 139.1 MB, and 257.6 to 97.6 MB with 2 cascades.
- What is left: the layers made ahead. Fewer at once (one build at a time) would cap a 4-cascade sun at 6, but
  holds an old layer longer; not done without a tile test.

## Far cascades every other frame: on by default (22 Dec, RTX 4090)

`rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame` (cascades from `far_cascades_from`
redrawn on alternate frames while the sun and camera hold still) is on by default after the 4090 line
(build f755e83f, grass bench meadow raster, 2560x1440, `--fixed-fps 30`, on/off/on/off in one launch):
"Render Shadows" 4.53 / 4.53 ms on vs 4.91 / 4.91 ms off (-0.38 ms), MultiMesh shadow cull 0.146 vs 0.168 ms; frame
medians 111.31 / 111.40 vs 111.71 / 111.62 ms. Stills: on vs off as close as on vs on (25.9 dB, wind moves the plants
between shots); no doubled or lagging far shadow edges at 100% crop.

### Taking turns (23 Dec)

All far cascades were drawn on even frames and none on odd ones, so the saving fell on every second frame and the slower
one set the 95th percentile. Each now keeps its own frame number, camera and matrices (`KeptCascade`) and is kept or
redrawn by itself: the first, third.. from `far_cascades_from` on are drawn on even frames, the second, fourth.. on odd
ones. The draws are the same over two frames. A single far cascade still alternates.

`docs/bench/shadow_cache --cached=0`, objects drawn a frame: mean 2,300 before and 2,299 after, 95th percentile 4,374 and
3,353. Pictures before and after: 75 to 94 dB uncached.

## A cross-fade's dots, and crowds in one pass (28 Dec 2026)

- A range fade keeps each pixel by interleaved gradient noise (Jimenez 2014) of its place on the target. A moving caster is
  drawn at its cascade's place in the atlas and a kept one in the layer's own texture, so the dots jumped when a caster came
  to rest: 117 pixels at 640x360 in a crowd half way to its cards on Mobile, 108 on Forward+, none now. Shadow passes now count the light's
  texels from the world's origin (`RenderSceneDataRD::set_dither_origin()`, `dither_pixel()`), lamps those of their own map.
- A cascade's number for a culled MultiMesh (`SHADOW_VIEW_FROM_CULL`) shared bit 16 with an animated MultiMesh's bone count.
  With an odd count, or one job for several cascades, single-pass cascades read the wrong cascade or bones, and a moving crowd lost
  most of its shadow until it stood still. The mark is now bit 2, that of indirect MultiMeshes, which are never culled.
- Left as it is: a kept layer picks each record's form from an eye up to 2 m behind the camera (`SHADOW_RECORD_EYE_STEP`),
  and its level of detail by the cascade's texel alone, so a few shadows can still change form once.
- A material that dithers itself reads `DITHER_COORD`: `FRAGCOORD.xy` on screen, the light's texel in a shadow pass.
  `FRAGCOORD` keeps its meaning, as materials also use it with `SCREEN_UV` and textures of the target's size. StandardMaterial3D's
  dithered distance fade reads it: 4,860 pixels at 640x360 changed under a fading box that came to rest, none now. Strand and
  card hair keep `FRAGCOORD`: they count as moving in every frame, so never go into a kept layer (tried, no gain). The crowds'
  cards too: they dither themselves in Compatibility alone, which keeps none.
- `docs/bench/crowds/states.tscn`: `shadow_moving`, `shadow_kept`, `shadow_dither`.

## What else reshapes a kept caster (23 Dec 2026)

A kept page redraws when a caster's version changes, and the version counted transforms and meshes only. These left the
old shadow standing until the sun moved, and count now:

- A material parameter, or a global one, that the caster's shape reads. The shader compiler lists what `vertex()` reads
  when it moves vertices, and what `fragment()` reads when it cuts pixels out (`ShaderData::shadow_inputs`, through the
  functions they call); setting one of those redraws its casters (`DEPENDENCY_CHANGED_SHADOW_SHAPE`). The camera
  cut-out's globals do not count: a game sets them every frame, and the cut-out leaves shadows whole. An animated
  material is left out: it redraws every frame, or its instance declares a bound and calls `bump_motion_version`.
- Vertices written in place (`mesh_surface_update_vertex_region`; `DEPENDENCY_CHANGED_MESH_VERTICES`, whatever motion
  bound the instance declares), new shader code, and `TIME` read by `vertex()` only
  to cut pixels out in `fragment()`.
- The main camera's distance. Far plants shrink, drop out and grow by it, which their declared sway does not say: a
  shrub kept at 200 m, where most copies are thinned out, still had that shadow once the camera stood beside it. A
  caster whose shape reads `MAIN_CAM_INV_VIEW_MATRIX` counts where the camera stands, in steps of 2 m near it and of up
  to a tenth of the distance beyond 20 m (`_shadow_camera_signature()`): the position, not the distance, for the plants
  of a block the camera stands in or walks along each have a distance of their own. Landscape3D's ground reads it for relief under a pixel and declares a bound of 0.
- Fire. PhysXFireSpread3D redraws the plants over the cells whose burnt state moved
  (`VegetationMotionBound::shape_changed_in()`).

Not seen: a texture rewritten in place under a still material (`bump_motion_version` is for that).
Test: `tools/raster_switches.py --only sun_cache -- --changes --shots=116,124,132,140,148,156,164,172,180,188`,
and `--cutout --shots=100,130`, which fails when a kept shadow is drawn again while only the cut-out moves.

## Swaying casters kept, movers drawn every frame (24 Dec 2026)

In the bamboo meadow nearly every caster sways by more than a texel, so the still layers hold little and each cascade
drawn is drawn almost whole. Counted by mesh (grass bench, `--bamboo-shot --weather --wind=7,0 --day=200 --raster`,
lavapipe, million triangles after the GPU cull): 15.8, 11.8, 7.2 and 2.0 in the four cascades. Shrubs and bamboo lead;
grass blades and tufts are about 5%, so leaving grass out of the maps, as Fortnite does, would save little here.

What others do:

- **Indiana Jones and the Great Circle** ([REAC 2025](https://www.enginearchitecture.org/downloads/REAC_2025_Indy.pdf),
  slides 43 and 44): "Closest cascade redraws dynamics every frame, and further cascades alternates to render every
  third frame"; far away, dynamic vegetation is drawn as static.
- **Unreal 5.7** (Nanite Foliage and Virtual Shadow Maps documentation): turn the wind off by distance, so that pages
  stay cached.
- **Fortnite Chapter 4** ([tech blog](https://www.unrealengine.com/tech-blog/virtual-shadow-maps-in-fortnite-battle-royale-chapter-4)):
  no grass in the maps, wind in the shadow pass stopped by distance.

Stopping the wind far away parts a plant from its shadow for good, and drawing everything less often makes the shadows of people and
cars step. So a kept cascade tells the two apart:

- **What goes places** (moved within the last 8 frames, skinned, particles, a crowd whose animation plays) is drawn on
  every frame, over a copy of the cascade without it. The copy is made after the cascade is drawn, and only while
  something moves in it: the meadow has none.
- **What sways where it stands** waits for the cascade's turn. The second cascade is drawn on even frames, the third and
  fourth on every second odd one. A tip at 1 m/s moves 3.3 cm in two frames at 60 fps, against a texel of 2.9 cm in the
  second cascade, and 6.7 cm in four, against 7.4 and 14.7 cm. Below 57 fps four frames are too long: the far two are
  then drawn on every odd frame.
- Something that starts to move after a cascade was drawn is still in it where it stood. That cascade is drawn again on the
  next frame.

Two faults of kept cascades came up and are fixed for all renderers: another view drawing into the shared atlas between two
frames did not redraw them (GrassField3D's far colour bake does so on each of its frames after a scene loads), and a layer made ahead for a turning sun was spread over frames in which its cascade was not
drawn, so it came too late. A layer that leads the sun no longer starts the next one at once.

Settings: `kept_cascades_draw_movers`, `swaying_casters_kept_from` (1), `far_cascades_kept_frames` (4). The Mobile renderer
does the same since the evening of 24 Dec 2026 (docs/ideas/mobile-shadow-caching.md, "Kept cascades"). What goes places is now also left
out where nobody sees its shadow, on both: it is tested against the receivers of the frame's own camera, whether the cascade is kept or
drawn (`docs/bench/shadow_cache` with 60 boxes: 121 to 52 shadow objects a frame, the same picture).

Counted in the same meadow at 60 fps, 1280x720 (million triangles, a line for each of four frames in a row):

| | 1st | 2nd | 3rd | 4th cascade | frame |
|---|---|---|---|---|---|
| all drawn | 15.2 | 11.8 | 6.9 | 2.1 | 36.0 |
| kept, frame 1 | 15.2 | 13.0 | | | 28.2 |
| kept, frame 2 | 15.2 | | 8.3 | | 23.5 |
| kept, frame 3 | 15.2 | 13.0 | | | 28.2 |
| kept, frame 4 | 15.2 | | | 2.3 | 17.5 |

On average 24.4. Keeping only the third and fourth for a second frame, as before, comes to 31.5. A kept cascade draws a tenth
more when its turn comes, since its receivers are padded for the camera's next frames.

Pictures against the same frames with every cascade drawn: 44 to 49 dB. What differs is single leaves of far bamboo, whose
shadows are up to three frames old: in that part of the picture 0.1 to 0.6 of 255 on average, where the leaves' own
motion changes 10 to 11 from one frame to the next, and the change from frame to frame is the same with and without. In
`docs/bench/shadow_cache` (`--fixed-fps 60`, `--set=far_cascades_every_other_frame:false` for the reference) the worst
128-pixel tile is at 52 to 58 dB at walking pace (`--speed=0.02 --sun-turn=0.0002`), and at 38 dB on the one frame on which
its boxes start (`--mover-from`), whose old shadows stand beside the new. At the bench's own 9 m/s a masked cascade is kept
for one frame only; there it is at 41.7 to 46.6 dB.

Since 24 Dec 2026 each viewport has an atlas and kept layers of its own (docs/ideas/shadow-atlas-per-view.md), so another view
no longer costs the main one its cascades. The rule below still guards the atlas that views share when there are many.

What keeps a cascade valid is the light's last draw into the atlas: it must have been the atlas's last draw, for the same
viewport, and the cascade's rectangle must follow from the same size, number of shadowed lights, place among them and number
of splits. Counting draws against frames is not enough: a view that skips the frame on which another draws has as many draws
as frames. `--other-view=0 --mover-to=0` draws that case: the far shadows were gone for two frames (16.5 dB in the
worst tile), and are at 51 dB and up now.

## Turns by measured cost (24 Dec 2026)

RTX 4090, main batch 4, the bamboo meadow in raster with the wind blowing, 1920x1080 to 2560x1440, `--fixed-fps 30`: every second
frame took 3.2 ms longer (16.8 and 20 ms, mean 18.3). With the shadows' compute raster off the two differed by 1.6 ms only: the
second cascade had been put on the even frames to fill them, since the clouds draw two frames' rays on every odd one
(`rendering/environment/sky/alternate_frames`), and in compute it became too cheap for that. At 30 frames a second the last two
cascades are drawn on every odd frame as well, beside the clouds, as four frames are then too long to keep them. So a fixed
order suits one set of costs at one rate, and each speed-up of either side undoes it.

What others do: Unreal scales virtual shadow maps, Lumen and others by budgets of their own, from the GPU's times
(`DynamicRenderScaling::FBudget`, RenderCore); it changes how much is drawn, not when. The Great Circle's order is fixed (above).
Nothing published was found that chooses the turns by cost.

`rendering/lights_and_shadows/directional_shadow/far_cascades_measured_turns` (on; `ShadowTurns`, servers/rendering/storage/shadow_turns.h):

- Two timestamps around the viewport give the GPU time of each frame, as dynamic resolution takes it: none inside the frame, where
  each would hold passes apart that run together, and none per cascade, since cascades are drawn together.
- Frames repeat every four. While the four medians of 32 frames differ by less than 2% or 0.2 ms, or by no more than chance, nothing
  happens.
- Else each kept cascade takes another turn for 24 frames. It is drawn as often as before, so a trial costs nothing on average. Least
  squares over those frames, by which cascades each drew, give a cost for each of the four frames and for each cascade, beside a
  steady drift for a camera that walks. Frames far from the fit are left out.
- Of the 32 ways to give turns, the one with the shortest longest frame is taken, if it gains 2%.
- It looks again when the medians leave what was predicted, at most every 600 frames, and less often while trials change nothing.
- A camera that turns has every cascade drawn in every frame: nothing can be told apart then, and nothing changes.

Not timed on the 4090 yet. The mean stays the same; what can move is the kept cascades' share, so the clouds' frames may stay the
longest: the nearest cascade is drawn in every frame.

Off on a CPU device, whose launches are compared with each other; `BERLENGA_SHADOW_TURNS=1` turns it on there, `0` off anywhere.
`--verbose` prints the costs after each trial. Tests: `tests/servers/rendering/test_shadow_turns.cpp`.

## See-through things are no casters (24 Dec 2026)

The shadow passes draw no blended surface (FLAG_PASS_SHADOW), but the culling before them took every material for a caster:
`material_casts_shadows()` found that a material casts nothing and then returned its fallback, true, a slip from Godot.
And the sun's cascades never asked about the material. So glass, water, smoke, spray and blended hair

- marked the shadow of every lamp near them as changed when they moved or animated, and the lamp drew its map again,
- were gathered, counted and uploaded for each cascade, then dropped.

Now a caster is what a shadow pass draws: `casts_shadows()` is the passes' own rule (`!uses_alpha_pass() ||
uses_depth_in_alpha_pass()`), so alpha scissor, hash, depth pre-pass and antialiased edges still cast. A see-through
overlay leaves the shadow of what it lies over. FLAG_CAST_SHADOWS, which the cascades read, follows the material, also when
that changes while running or a particle system gets its mesh late.

A lamp with a few still boxes and 201 moving glass ones in reach: its shadow took 229 objects a frame on Mobile and 10 on
Forward+ (which gathers small ones into one draw), now 0, as nothing that casts moves. Under a sun on Mobile 280 to 9.
Pictures the same bit for bit on Mobile, Forward+ and Compatibility.
