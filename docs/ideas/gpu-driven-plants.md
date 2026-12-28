# GPU-driven plant rendering

Status: research and design 6 Dec 2026; step 1 being built. Item 5 of the optimisation plan
(docs/ideas/optimisation.md; survey page "Berlenga Optimisation Survey"). Follows
[grass.md](grass.md) "GPU grass", [far-ring-occlusion-streaming.md](far-ring-occlusion-streaming.md),
[vegetation-lod-streaming.md](vegetation-lod-streaming.md) and [hlod.md](hlod.md). Stays compatible with
[mega-geometry.md](mega-geometry.md) (cluster BLAS, partitioned TLAS).

## The cost

RTX 4090, bamboo meadow shot, raster realtime (2560x1440 out, DLSS from 0.75), run F2 (4 Dec), last frames:

| pass | ms |
| --- | --- |
| Render Motion Pass (every moving plant and grass blade, colour + motion vectors) | 51.6 |
| Render Directional/SpotLight Shadows | 14.3 |
| Render Depth Pre-Pass | 8.3 |
| Render Opaque Pass (everything that does not move) | 1.1 |

The motion pass is about 52 of 74 ms of geometry passes. Every plant sways in `vertex()`, so every plant draws there.
What its vertex stage does, read from the code:

- `scene_forward_clustered.glsl` runs the material's `vertex()` **twice** per vertex in the motion pass (once at the
  previous frame's time, once at this frame's), then once more per vertex in the depth prepass and once per shadow
  cascade, and once more in the path tracer's capture.
- PlantGenerator's plant shader calls `plant_wind(root, h)` twice per vertex (leaf cards, main bend), both at the
  plant's root and one height: a per-plant value. `weather_wind()` behind it sums the Kaimal gust waves
  (`GUST_COUNT` texel fetches and cosines), three curl-noise octaves of the eddy field (8 hashes each, with
  gradients), the terrain wind, shelter and patches. Also per plant but per vertex: `grass_ground_opened(root)`,
  `snow_pack_at(root)`, `fire_state_at(root)`, `vegetation_far_scale()`, the Kaimal resonant amplitude (a `pow`),
  and two `inverse(mat3(MODEL_MATRIX))`.
- GrassField3D calls `grass_weather_wind()` (the same gust loop with each wave through the blade's transfer
  function, and the honami term) per blade vertex at the blade's root: a per-blade value.

So the same per-plant numbers are worked out per vertex, about 2 + 1 + cascades times a frame. A bamboo grove is
about 600k triangles. This is the first debt to pay. The rest of the 52 ms (fragment shading, overdraw, vertices of
plants hidden behind others or outside a cascade's receivers) is what culling and LOD pay. The vegetation thread's
raster cost split runs (grass vs plants vs shadows) and `bamboo_raster_nomv` (no motion vectors, one `vertex()` call)
will divide it on the PC.

## What the engines do (primary sources read 6 Dec)

### Wind once per plant

| Source | Method | Lesson |
| --- | --- | --- |
| Crysis, CryEngine 2 (Sousa, "Vegetation Procedural Animation and Shading in Crysis", GPU Gems 3 ch. 16, 2007) | Main bending from per-object wind constants set on the CPU, detail bending per vertex from painted weights | The wind a plant feels is an instance constant; the vertex only applies the bend. Our shader already follows the bend part |
| Alan Wake 2, Northlight (Kandar, "Large Scale GPU-Based Skinning for Vegetation in Alan Wake 2", GDC 2024, slides) | Plant skeletons animated procedurally in compute every frame, then pre-skinned once; every pass and the BVH read the skinned vertices | Vertex wobble in the material was rejected: it "makes pre-skinning more expensive". 4,700 skinned plants, 270,000 bones, 6.9 M vertices: 1.45 ms on PS5. BVH refit by distance cascades: full rate, 1/2 at 10 m, 1/3 at 20 m, 1/4 at 40 m |
| Unreal Engine 5.7, Dynamic Wind for Nanite Foliage (Epic docs, experimental) | "Simulating the bones of skeletal plant meshes on the GPU, instead of offsetting vertices in the material"; each bone a spring driven by the global wind, forces, push capsules | Plants that feel only the global wind share a few simulations; a plant reached by a local force gets its own (budget 256 per mesh), then blends back |
| God of War (Feeley, "Interactive Wind and Vegetation in God of War", GDC 2019) | Wind fluid simulated on a grid; plants are "wind receivers" | The wind field is one shared simulation, sampled per plant |
| Ghost of Tsushima (Rockenbeck, "Blowing from the West", GDC 2021; Wohllaib, "Procedural Grass in Ghost of Tsushima", GDC 2021) | Wind simulated once; grass blades made per tile in compute each frame | The per-blade work moves to compute, the vertex only draws |

All of them evaluate the wind once per plant (or per bone) per frame in compute and let every pass read the result.
None evaluates a wind field per vertex per pass.

### GPU culling, LOD and far forms

| Source | Method | Lesson |
| --- | --- | --- |
| Assassin's Creed Unity (Haar and Aaltonen, "GPU-Driven Rendering Pipelines", SIGGRAPH 2015) | Instances and 64-triangle clusters culled in compute (frustum, two-phase occlusion against a depth pyramid), compacted into indirect draws | 2.3 ms GPU at 1080p on Xbox One. Shadow cascades culled against reprojected camera depth: 30 to 80% of shadow triangles go |
| Frostbite (Wihlidal, "Optimizing the Graphics Pipeline with Compute", GDC 2016) | Compute culls instances, clusters and triangles before the draw; compaction into indirect args | Culling pays most where the vertex stage is the cost, which is our case |
| Nanite (Karis, Stubbe, Wihlidal, "A Deep Dive into Nanite Virtualized Geometry", SIGGRAPH 2021) | Two-pass HZB: draw last frame's visible set, build the pyramid, test the rest against it, draw what turned visible | Rejects reprojection as "always approximate and not conservative". Two passes are conservative |
| Ghost of Yotei (Sucker Punch tech deep dive, PlayStation Blog, Oct 2025) | Compute jobs occlusion-cull, allocate and fill draw records | "Over one million trees, rocks, and bushes are culled down to about sixty thousand individual items" |
| Ghost of Tsushima grass (Wohllaib 2021) | Blades from a position hash per tile, frustum and distance culled per blade, two vertex counts (15 near, 7 far), smooth density falloff per blade | Per-blade LOD, not per tile |
| Octahedral impostors (Brucks, 2018; in the fork as plant_impostor.cpp) | A plant baked from a grid of directions, one quad far away | The fork has them, chosen per cell on the CPU |
| Visibility buffer (Burns and Hunt, JCGT 2013) | Depth + triangle id first, shading once per pixel | Decouples shading from overdraw; later step, after culling |

### The newest work (2025-2026), checked 6 Dec

| Source | What it does | What it means here |
| --- | --- | --- |
| UE 5.7 Nanite Foliage (Epic docs, experimental, Nov 2025) | Assemblies: branches and fronds as micro-instances (up to 65k parts per tree), their transforms made during cluster culling; voxel clusters (4x4x4 bricks) take over from triangles at range instead of LODs or billboards; wind from bones, not vertex offsets (100k bones about 0.1 ms), skinning stops under 0.1 screen size; vertex offsets rejected for loose bounds and per-material raster bins | Confirms step 1's direction (per-plant, not per-vertex, wind) and that the next form of it is a few bones per plant; step 4's far form should be a volume (voxel or aggregate), not a card |
| NVIDIA, "Real-time Path Tracing of Massive Dynamic Foliage" (ACM, 2026) | 60 million animated plants, 25 km2, path traced at 60 fps on a 4090 (1440p to 4K with DLSS, 1 spp): skeletons merged within an error bound, thin-feature-aware simplification, twig clusters as boxes with opacity micromaps, animation stops past a distance, small far plants stamped into the terrain and large ones baked into aggregates, quadtree groups of 1024 instances | The path-traced side of the same problem: belongs to the Mega Geometry and optimisation threads (routed); the far rules (stop animating, stamp, aggregate) apply to raster step 4 too |
| AMD, Gruen, "Ray Tracing Massive Amounts of Animated Geometry" (HPG 2026) | Tetrahedral cages: the plant's BVH stays static, the cage moves, rays are mapped into rest space | Already in the fork (tet cages); instance_state can feed the cage's per-plant wind once the cages read it |

## Design

The path tracer settles one rule (grass.md, "What fits this engine"): it traces every plant, seen or not, so the
MultiMesh records stay the full set. Everything below is either shared by raster and tracing (step 1) or a
raster-only selection over the full records (steps 2 to 4). Path tracing must not remove detail.

### Step 1: instance state, wind once per plant per frame

A new shader type, `shader_type instance_state;`, run in compute once per MultiMesh record per frame. Its `state()`
reads the record (`TRANSFORM`, `INSTANCE_CUSTOM`, `COLOR`), `MODEL_MATRIX` (the drawing instance's), `TIME`, the
main camera and any global uniform (the weather's maps), and writes up to four vec4s, `STATE_0` to `STATE_3`. A
MultiMesh takes one with `RenderingServer.multimesh_set_state_material()` (`MultiMesh.state_material`).

- The engine runs it for every MultiMesh with a state material that a pass of this frame draws (camera, shadows,
  path tracer capture), once a frame, before the first pass, writing two halves: this frame's (at `TIME`, this
  frame's model matrix and camera) and the previous frame's (at the previous time, matrix and camera). The second is
  what the motion pass's previous `vertex()` call reads, so motion vectors stay as today, with no history to keep.
- Spatial `vertex()` reads `INSTANCE_STATE_0` to `INSTANCE_STATE_3` and `INSTANCE_STATE_VALID`. Valid is false
  where nothing wrote a state (no state material, the Mobile and Compatibility renderers, the path tracer's hit
  shaders when they re-run `vertex()` for varyings): the shader then works the values out inline, as now. Same
  formulas both ways, so the picture does not change.
- Buffer per MultiMesh, set 2 binding 1 beside the records: a header vec4 (vec4s per record, records, valid), then
  the current half, then the previous half.
  Held only while something draws the MultiMesh (mobile-instance-state.md, "Memory").
- PlantGenerator's plant shader moves `plant_wind()`, ground opened, snow pack, fire state, far scale and the
  resonant amplitude into its state shader. Each `vertex()` keeps only the bend.
- GrassField3D's blade wind waits for step 3: the blade's wind height and natural frequency come from its height
  after burn, grazing, climate, mowing, fairy rings and trampling, a long chain in `vertex()` that a state shader
  would have to repeat. Step 3 builds blades in compute, where that chain runs once per blade anyway.

Expected: the wind's cost leaves the per-vertex passes entirely (for a 600k-triangle grove, about 300k vertices x
(2 + 1 + cascades) evaluations become one per plant). Checks: raster and PT frames before and after at 100%
(cloud), and the bamboo raster realtime run with the GPU profile on the PC.

**Built, 1b (8 Dec): trees' leaf wind and the far impostors once per plant.** After step 1 (plants) and 3d/3f
(grass), two wind users still sampled the weather per vertex in every pass:
- **Tree leaf flutter** (`TreeGenerator._flutter_material`): the full `weather_wind()` (gust waves, three curl-noise
  eddies, four vortices, terrain and shelter maps) at every leaf vertex, in the prepass, colour, motion and every
  shadow cascade, only to scale the flutter by the speed. Its `instance_state()` now samples the speed over the
  tree's root at four heights a factor 3.3 apart (1, 3.3, 10.9, 35.9 m) into STATE_0; `vertex()` reads it back by the
  leaf's height above the root, linear in log height (the wind profile is logarithmic in height). This is the form of
  Unreal 5.7's Dynamic Wind for Nanite foliage (Epic docs, 2025-2026): the wind is sampled per simulated bone, not per
  vertex. Each leaf keeps its own phase and rate. What is lost is the wind's variation across one crown at one height
  (gust waves are about 10 m long at 6 m/s): flutter amplitude only, millimetres. Beech stand on lavapipe, 8 m/s
  weather wind, raster: 65.1 dB vs the per-vertex wind (149 px differ).
- **Far impostors** (`plant_impostor.cpp`): the plant's mean lean wind and far scale were sampled at the root by each
  of the quad's vertices. Its `instance_state()` writes them exactly as PlantGenerator's (STATE_0 = wind in the
  plant's frame, far scale).
Both fall back to the inline formulas where no state is written (single rigged trees, path tracer hit shaders).
Previous halves come from step 1, so their two-call motion vectors stay as before. Bench: `trees --stands --plot=N
--weather-wind=U [--no-instance-state]`, `vegetation --far-trees --weather-wind=U [--no-instance-state]`.

### Step 2: GPU culling into indirect draws (raster)

**2a, built (6 Dec): per-instance view culling.** While a camera or shadow pass's render list is filled, each
MultiMesh element of 64 or more instances gets a job for that view (one per MultiMesh and view, shared by its
surfaces and by the camera's opaque, motion and alpha lists) and an indirect draw command per surface with that
surface's LOD index count. Before the pass draws, a compute pass (`multimesh_cull.glsl`) tests every record's box
against the view's planes and appends survivors to the job's index list; a second dispatch copies each job's count
into its commands' instance counts. The draw is `draw_list_draw_indirect`, and the vertex stage reads its record
through the list: `INSTANCE_INDEX` (so `INSTANCE_ID`, the record read and the instance state) becomes the record's
own index. The list offset rides in the per-draw instance data's spare float (`compressed_aabb_position_pad.w`); the
lists are set 1 binding 43.

- Boxes: the mesh's AABB (its custom AABB when set) through the record and node transforms (Arvo), grown by a
  third of its longest side for wind and other vertex motion.
- Shadow views drop the near plane: casters between the light and the cascade still shade it. Dual-paraboloid
  shadows and multiview are not culled.
- The path tracer's lists never set a view, so it keeps every instance.
- Buffers grow at the next frame from what the last one needed; a job that does not fit draws uncut that frame.
- Setting `rendering/gpu_driven/multimesh_culling` (on, read every frame); benches `--no-mm-cull`;
  `BERLENGA_MM_CULL_STATS=1` prints `MM_CULL jobs= commands= instances= drawn=` (reads back, stalls).
- Cloud check: 4,000 boxes under TAA and a shadowed sun, bit-identical on vs off, 74% of instance-views kept; fern
  stand bit-identical; PT unchanged.

**2b, built (6 Dec): the motion pass culls against the prepass's depth.** Moving plants are drawn twice for the
camera: in the depth prepass (with the static world) and again in the motion pass (colour and motion vectors), which
is the 52 ms pass. By the motion pass the prepass's depth is complete, so a depth pyramid of it (farthest depth per
texel, half resolution and down; `depth_pyramid.glsl`; Greene, Kass and Miller 1993) tells for sure which instances
the depth test would reject. The motion list's MultiMesh elements get their own jobs flagged for occlusion; after
the prepass, `_mm_cull_dispatch_occlusion()` builds the pyramid and runs them: box corners through the prepass's own
(depth-corrected, jittered) view projection, the level where the footprint is two texels, hidden when the box's
nearest depth is behind the farthest depth there. Exact, not temporal: no reprojection and no last-frame list, so
nothing can pop. Without a usable depth (no prepass, MSAA, reflection probes) the jobs cull by view only.
Setting `rendering/gpu_driven/occlusion_culling`; benches `--no-occlusion`. Cloud check (FSR 2 so the motion pass
runs, 4,000 boxes, a wall): 1,048 fewer instances drawn, frame bit-identical to culling off.

**Later: the prepass too (two-pass, Nanite and Anvil).** Draw last frame's visible set into the prepass, build the
pyramid, test the rest, draw the newly visible. Shadow cascades: cull casters whose shadow falls only on receivers
hidden from the camera (Haar and Aaltonen's camera-depth reprojection per cascade).

### Step 3: grass made in compute with per-blade LOD

Stage 3b of grass.md: blades from the tile records (stage 3a, already on the GPU) culled per blade and drawn with a
near and a far blade (Tsushima's 15 and 7 vertices), density falling per blade by rank. Raster only; the path tracer
keeps the tile records.

**Built, 3a (6 Dec): blades the shader drops are culled.** `instance_state()` gained a writable `CULL`: a record it
sets is left out of step 2's lists (every view, shadows too) when this frame's pass ran. The flags sit after the state
halves in the state buffer, one float per record; the cull job skips a record only when the buffer's stamp is this
frame's time, so a stale or missing pass drops nothing. GrassField3D's blades and crop tillers set it for blades the
vertex shader shrinks to zero: past the outer band (the dither order, Tsushima and Horizon) and far ring blades
thinned out by rank (Wohllaib GDC 2021). The tests are vertex()'s own with a margin, so only blades certain to be gone
are dropped. The path tracer never reads the lists. Cloud: a test MultiMesh dropping every other record draws half;
the grass bench frame is bit-identical with culling on and off. Main view, culling on, instance state on vs off:
1.23 M to 0.95 M blades drawn (default meadow), 1.60 M to 1.00 M with the far rings (`--far-grass=rings`), frames
bit-identical.

**Built, 3b (6 Dec): each MultiMesh instance takes its own LOD.** Before, a MultiMesh drew every instance at the LOD of
the point of its bounds nearest the camera, so a stand or rock field reaching the camera drew all its far instances at
full detail. Now the cull job sorts survivors into up to 8 LOD bands (of longer chains the 8 that save the most: vegetation-lod-streaming.md, section 11) by the same test a lone mesh instance gets
(`_fill_render_list()`: distance to the box times the LOD multiplier, at least the shadow floor, against each level's
error times the scale, here with the record's own scale too), and the element draws one indirect draw per band with
that LOD's indices; band b's list follows band b-1's and is reached through the command's first instance. This is the
per-instance LOD every GPU-driven renderer does in its cull pass (Haar and Aaltonen 2015; Wihlidal 2016; UE's
instanced static mesh LOD), here with Godot's own error metric, so a MultiMesh now matches the same plants as separate
instances. Setting `rendering/gpu_driven/multimesh_lod`, benches `--no-mm-lod`; stats print the bands. Cloud checks
against the same scene as separate MeshInstance3Ds (the engine's per-instance LOD): plant stand 52.8 dB (37.4 dB
before, the whole stand at its nearest LOD), 2,400 LOD'd spheres 45.1 dB, with shadows 47.3 dB. The path tracer keeps
its own LOD choice.

**Measured and dropped, 3c (6 Dec): a far blade for grass.** Tried as every other row of the blade strip (an
index-only LOD, Tsushima's near and far blade) with its error from the bent blade's sag over the longer span. At that
bound the default meadow's farthest crop changed to 31 dB against full blades (sub-pixel blades toggle whole pixels);
at four times the bound, which would pass the gate, no blade reaches the switch before the outer band fades it. Blades
are 4 segments already, so there is nothing left to take; not built.

**Built, 3d (8 Dec): the blade's wind once per blade per frame.** Step 1 left GrassField3D's blade wind in `vertex()`
because its height chain was long. Tier 1 on the 4090 (7 Dec) left the meadow raster at 82 ms median, with the plant
passes bound by their vertices: the motion pass fell from 54.2 to 15.4 ms when instance state and culling cut what each
vertex does and how many run. What each blade vertex still worked out was the weather's wind through the blade's
oscillator, `grass_weather_wind()`: 24 Kaimal gust waves (a texel fetch, a cosine and the transfer function each), the
honami's two resonant waves, the shelter and patch terms. That is per blade, yet ran for each of a blade's 10
vertices, twice in the motion pass, then in the depth prepass and in every cascade it reaches.

Research (newest first):
- Ghost of Yotei (PlayStation Blog tech deep dive, Oct 2025): instance processing almost wholly on the GPU, compute
  jobs culling and filling draw records for runtime content like flower fields; double Tsushima's grass.
- AMD GPUOpen, "Procedural grass rendering" (mesh shaders, Mar 2024): per-blade values (position, facing, height) worked
  out once per blade, then each vertex only evaluates the Bezier at its parameter and projects it.
- Alan Wake 2 (Kandar, GDC 2024): vegetation animated in compute once a frame; per-vertex wobble in the material was
  dropped because it repeats work in every pass.
- Unreal 5.7 Dynamic Wind for Nanite Foliage (Nov 2025, experimental): the wind simulated on the GPU per plant bone,
  not offset per vertex in the material.
- Ghost of Tsushima (Wohllaib, GDC 2021): the per-blade data, including its wind sample, is written by compute per
  tile; the vertex shader reads it and bends the blade.

Built: GrassField3D's `instance_state()` now works out the blade's stand (season, burn regrowth, grazing, drylands,
mowing, fairy rings, terracettes: one shared `grass_blade_stand()`, so compute and `vertex()` get the same height),
then its wind at two thirds of that height and its terracette step, and writes them as `STATE_0` (wind in the blade's
frame, terracette lift). `vertex()` reads them when `INSTANCE_STATE_VALID`, else works them out as before (path tracer
hit shaders, Mobile, no state pass). Blades the pass culls get no state. One vec4 a blade per half: 32 bytes a record.
The crop tillers keep the cull-only state. Everything after the wind (trample, snow, melt, ruts, lodging, deer beds,
flood, fire, hay) stays per vertex: each is a texture read or two, and only the wind was costly.

Cloud, grass bench (`--weather --taa --raster --frames=14`, `--fixed-fps 30`, 960x540): `--no-instance-state` gives
the same frame to the byte as before the change (the inline path is untouched). With the state, 19 pixels differ by
1/255 (97 dB) under TAA and 4 without (104 dB): last-bit float differences between the compute and vertex compiles of
the same wind sum. Lavapipe frame time (wall, 6 live frames, median, two rounds): 7.86 s before, 5.59 s after (-29%);
10.6 s with no instance state at all. Lavapipe runs vertices on the CPU, so this is the vertex share only; the PC A/B
(`next-batch-gpu-driven.md`, `raster_noblade_state`) gives the 4090's number.

**Built, 3f (8 Dec): the blade's whole pose once per blade per frame.** The motion pass (15 to 21 ms of the 4090's
82 ms meadow frame, the largest pass after the sky) is the colour pass of everything that sways, and it runs
`vertex()` twice (this frame and last). From the cull stats, a 1080p meadow frame draws about 200k blades of 10
vertices in it, so about 4 M `vertex()` calls against about 1.5 M fragment lanes; every depth and shadow pass runs
the same vertex work again. After 3d the wind was per blade, but the rest of the pose was still per vertex: the
stand (season, burn, grazing, drylands with their noise, mowing, fairy-ring noise, terracettes), trampling, snow,
the melt swirl, ruts, dormancy, lodging, deer beds, flood combing, fire, hay, the outer band's or far ring's scale
and the ground lifts.

Research (newest first): Unreal 5.7 (Nov 2025) moved Nanite foliage from World Position Offset to GPU skinning,
because WPO "is generally not suitable for Nanite due to its increased rendering cost", and added an experimental
per-pixel motion-vector offset so the previous frame's offset is not worked out by a second vertex evaluation
(Looman, "Unreal Engine 5.7 performance highlights"). Ghost of Tsushima (Wohllaib, GDC 2021) and AMD's mesh-shader
grass (GPUOpen 2024) keep everything about a blade except its curve parameter in per-blade data. So: the pose per
blade, the vertex only bends.

Built: `grass_blade_pose()` works out the whole pose; `instance_state()` writes it as STATE_0 to STATE_2 (lean and
turn, height, width; bitten share, band scale, flags, ground sink; hay shift and lift, terracette step), each half
at its own time. `vertex()` reads it and only bends, tapers, widens to the camera and lifts; what the fragment needs
(grazing, hay, cut, fairy ring, melt, flood, snow cover) comes from the same function called for those outputs only,
which a depth or shadow pass drops entirely. 96 bytes a blade per half against 3d's 32.
`GrassField3D.blade_pose_state` (on) chooses it; off keeps 3d (a different shader: the field rebuilds). Bench
`--blade-wind-state` (3d) and `--no-blade-state` (neither).

Cloud, grass bench as 3d: off is byte-identical to before 3d; `--blade-wind-state` is byte-identical to the 3d build;
the pose differs from before in 20 pixels by 1/255. Lavapipe frame (two rounds, min): 3d 6.54 and 6.37 s, 3f 6.28 and
6.16 s (-3%). Lavapipe shades on the CPU, where the fragment work dominates; the 4090's split comes from the frame
graph thread's pipeline statistics (next-batch-motion-diag.md) and the PC A/B lines.

**Measured and not built, 3e (8 Dec): one batched dispatch for the tile fill.** The 4090's meadow raster ran 82 ms
median, 162 ms at the 95th percentile, and tile crossings were the suspect. Ghost of Tsushima (GDC 2021) and Unreal's
GPU PCG (5.7) keep blades on the GPU and group their dispatches, which was the planned fix. Measured first on the cloud
(`BERLENGA_GRASS_TILE_PROF=1`; bench `GRASS_TILE_BUILDS`, `GRASS_REALTIME_FRAMES`, `GRASS_DOLLY`):
- The bamboo shot's camera is still. No tile was built in its timed frames, and the frame times were flat (median
  42.1 s, min 41.4 s on lavapipe). The slow frames on the 4090 are something else; the new per-frame list in
  GRASS_REALTIME_FRAMES will show their pattern on the next run.
- Walking (`--dolly`, 0.3 m a frame): a near tile costs 0.1 to 0.2 ms of CPU (candidates about 0.07, fill dispatch
  queued 0.03 to 0.07, node 0.01). Batching the dispatches would save hundredths of a millisecond.
- The 24 to 77 ms the update seemed to spend freeing a replaced tile is `RendererSceneCull::free()` running
  `update_dirty_instances()` (11 to 36 ms here) for every instance dirtied that frame. That runs before the frame is
  drawn anyway, so the tiles move the work earlier and add none. Far rings: the same 20 to 30 ms on the frames that
  free a ring tile.
Not built. Who dirties so many instances each frame is a question for the next CPU profile on the PC (the meadow is
GPU-bound there).

**Built, 3g (8 Dec): last frame's position from the one vertex() call.** The motion pass (15 to 21 ms of the 4090's
82 ms meadow) runs `vertex()` twice per vertex: once for last frame at `PREV_TIME` with last frame's transforms, and
once for this frame. The two calls share nothing the compiler can merge, because last frame's call reads its own vertex
stream, transform and MultiMesh record.

Research (newest first):
- Unreal 5.7 (Nov 2025) added an experimental per-pixel "Motion Vector World Offset" output
  (`r.Velocity.PixelShaderMotionVectorWorldOffset.Supported`). It works only in a separate velocity pass for
  non-Nanite meshes, and a forum thread (2025) reports that it does nothing. It is an approximation the material
  supplies.
- Unreal's `PreviousFrameSwitch` lets a material give its own expression for last frame's offset. It still runs in
  a second evaluation.
- Unity 6 URP has two modes for shader motion vectors. "Time-Based" runs the vertex graph twice, current and
  previous time, as Godot does. "Custom" adds a vertex output: "a 3D local object space offset for each vertex from
  where it was in the previous frame", applied before the projection. One call.
So the established one-call form is a material output for last frame's position, in object space, projected by the
engine with last frame's transforms. That is what is built, exact rather than approximated.

- Builtins (vertex): `PREVIOUS_VERTEX` (write), `PREVIOUS_VERTEX_WANTED`, `INSTANCE_STATE_PREVIOUS_0` to `_3` with
  `INSTANCE_STATE_PREVIOUS_VALID` (last frame's half of the instance state), `PREVIOUS_MAIN_CAM_INV_VIEW_MATRIX`.
  `PREV_TIME` already existed. Mobile, Compatibility and the path tracer map them to false or a dummy.
- Template (scene_forward_clustered.glsl): a material that writes `PREVIOUS_VERTEX` skips the previous-frame call
  where the vertex stream, the instance transform and the MultiMesh record (all fields) equal last frame's. It then
  projects `PREVIOUS_VERTEX` with last frame's transform, record and camera, in the order the second call used
  (`previous_vertex_clip()`). Everything else takes the two calls as before, for example a tile whose buffer was just
  written or a moving instance. The first build without the record test differed in 36,000 px, because records
  rewritten in the first frames were read as this frame's.
- Grass: `grass_blade_point()` (bend, arch, taper, view widening, fade, steps) runs once with this frame's pose and
  once with last frame's (the state's previous half, else `grass_blade_pose()` at `PREV_TIME`). The blade's
  setup and fragment values are shared.
- PlantGenerator plants: `plant_pose()` (card reduction, leaf wind, bend, trample, snow, sway, far scale, fire,
  ruts) runs at both times. Their hashes, trample reads and rest pose are the same expressions in both, so the
  compiler keeps one copy.
- Not changed: crops, tree leaf flutter (trees thread), impostors. They keep two calls.
- Setting `rendering/gpu_driven/motion_previous_vertex` (on, read every frame). Benches (grass, plants, landscape):
  `--no-motion-previous-vertex`.

Cloud, grass bench with TAA (motion vectors on), 14 frames at fixed fps:
- Off is byte-identical to the 3f build (1 px by 1/255).
- On vs off: 79.7 dB, 364 px differ, worst 8/255. Debug runs that compared both paths per vertex found every motion
  vector within 1e-4 NDC (0.05 px) except flower heads in just-rewritten records, which the record test now sends to
  the two calls.
Lavapipe shades on the CPU, so its timing says nothing about a vertex-bound pass. The 4090's Render Motion Pass time
and pipeline statistics (vs invocations) decide it.

**Built, 3h (24 Dec): what the fragment needs of a blade, once per blade too.** After 3f each vertex still called
`grass_blade_pose()` a second time for the fragment's values (grazing, hay, cut, fairy ring, melt, flood, snow), and
then the colour field's noise twice, salt, the regrowth's flush, wetness, frost and the ground's slope, though
all of it is the same for every vertex of the blade. A profile of the grass scene on Mobile (lavapipe, 64x36,
so vertices only) put about half of the blades' cost there.

Research (newest first): no 2025 or 2026 talk on grass was found that goes further than per-blade data from compute.
Thrive: Heavy Lies the Crown (Unity, June 2025) makes and culls every plant's record in one compute dispatch and draws it
indirectly; AMD's mesh shader grass (GPUOpen 2024) and Ghost of Tsushima (Wohllaib, GDC 2021) keep all of a blade but
its curve parameter in per-blade data. That is what this step finishes.

- `grass_blade_shade()` works those values out, for `instance_state()` and for a `vertex()` without a state (the path
  tracer, its rest records, a phone without the storage buffer). Only the compute pass's current half runs it.
- STATE_3 and the pose's flags and hay shift hold them, packed: 30 bits a float, with the exponent's top bits held so
  that no word is a NaN, an infinity or a denormal. The drift of the colour field is kept (14 bits), not the tint, so the
  tint is worked out in full precision and does not band; it also stays right for a second camera, as nothing in the state
  depends on one. Snow depth has 16 bits (0.12 mm), a cut blade's shift 15 bits an axis (0.08 mm).
- Left per vertex: snow by the vertex's own height, the blade's half width, the easing of normal and tint with distance.
- Memory: 128 bytes a blade in place of 96 (both halves; the previous half does not use its fourth vec4).

Cloud, lavapipe, Mobile, 64x36, grass of radius 12 and density 300 with one shadowed sun, GPU time of a frame, medians
of two launches each: 494 and 478 ms before, 400 and 438 after; with no blades drawn 231 to 298. Four more launches in the
order before, after, after, before, on an idle machine: 551, 442, 416, 502 ms (213 to 232 without blades). One launch each
at a phone's 1280x720: 631 ms before, 518 after (255 to 267 without blades). Not measured on a phone or the 4090. Pictures, before against after: without a state byte-identical; plain grass 75.6 dB, no pixel off by more
than 16/255; every map at once (grazed, four meadows mown, flood, regrowth, snow, wet, frost, salt; wide view) 43.4 dB on
Mobile and 43.3 dB on Forward+, about 200 of 518,400 pixels off, all single pixels on the edges of cut hay, whose shift is
rounded; path traced, a settled frame is byte-identical.

### Step 4: far forms chosen on the GPU

The impostor, shell and HLOD switches move into step 2's pass: a record past its species' impostor distance goes to
the impostor list instead of the mesh list, per frame, with the same dither the CPU switch uses.

**Built (6 Dec): visibility ranges per record, with an opaque dithered crossfade.** VegetationField3D swaps forms
(near mesh, far mesh or impostor, crown hull) by holding the same records in a MultiMesh per form with adjoining
visibility ranges, fading themselves. Godot measured a range to the MultiMesh's centre and faded the whole cell with
alpha blending: every cell in a margin went to the sorted transparent pass with no depth prepass, two copies of each
plant were blended, and the swap moved a cell at a time. Now, in the camera's raster views, the cull job applies the
instance's range to each record by the record's own distance (to its origin, which every form of a plant shares):
records out of range are dropped, records in the margin carry their fade in the list entry's top byte, and the
fragment discards against interleaved gradient noise (Jimenez 2014), the outgoing form keeping the pixels above the
share and the incoming one those below, so each pixel shows exactly one form, opaque, through the prepass. This is the
per-instance dithered LOD crossfade of UE's instanced foliage and of Unity 6's GPU Resident Drawer (LOD Group
crossfade per instance on the GPU), and it follows the standing rule of discard over alpha. RendererSceneCull widens
those MultiMeshes' range tests by half their box's diagonal so a cell stays drawn while any record may be in range;
both sides use the same conditions (setting `rendering/gpu_driven/multimesh_visibility_range` and MultiMesh culling
on, 64 or more records, not path traced, not reflection probes, one view). The path tracer keeps its own swap (no
margins). VegetationField3D's lazy near cells set the far cell's begin only once the near cell exists, so no plant can
be dropped before its near form is there. Benches `--no-mm-ranges`. Cloud: 9 x 8 cells of 64 records with a sphere to
30 m and a box past it, camera 25 m up: each record swaps on its own in a 6 m dithered ring (before, every cell showed
boxes, its centre being past 30 m); other frames bit-identical with the change.

Not yet: one MultiMesh holding every form (one job, records sorted into per-form lists as the LOD bands are) would
save the duplicated records and jobs; it needs a MultiMesh with several meshes, an engine API change.

### Step 5a: cluster culling for big meshes (built)

The instance tests above keep or drop a whole rock, trunk or cliff piece. A big mesh mostly in view still draws its
back half, its off-screen part and the part behind the hill. Every GPU-driven renderer since AC Unity culls at a
finer grain, clusters of 64 to 128 triangles (Haar and Aaltonen 2015; Wihlidal 2016; Nanite 2021), for frustum,
backfacing normal cones and the depth pyramid. Without mesh shaders (the Mega Geometry thread's raster path takes that
route) the clusters become indirect draws.

- Clusters are built when a surface is made, for the full mesh and every LOD that keeps at least
  `rendering/gpu_driven/cluster_culling_min_triangles` (4096): meshoptimizer's meshlets (128 vertices, 128
  triangles, cone weight 0.25), the level's triangles in cluster order in a second index buffer, and a 64-byte table
  row per cluster (bounding sphere, cone axis and cutoff, cone apex, index range). Godot winds front faces clockwise,
  meshoptimizer counter-clockwise, so the cone is computed from the triangles with two corners swapped. Degenerate
  triangles (meshoptimizer drops them) fall out; they drew no pixels.
- Per view, each drawn band of a culled MultiMesh (step 3b) and each lone mesh at a level with clusters gets a cluster
  job. A compute pass tests each surviving record x cluster: frustum against the sphere (scaled by the record, with
  the 0.33 x size margin when vertex() moves vertices), the apex cone test (camera views only, back-face culled
  materials, unmirrored near-uniform transforms, no vertex()), and in the motion pass the depth pyramid of step 2b.
  Survivors are counted per cluster and their list entries (fade bits included) appended to the cluster's own list.
- A second pass turns each cluster with any survivors into one instanced indexed draw over its list (index range,
  survivors, first instance = where its list sits past the instance job's), compacted with a GPU-written count
  (Vulkan 1.2 `drawIndirectCount`, now in RenderingDevice as `draw_list_draw_indexed_indirect_count`). One draw per
  cluster instead of one per record x cluster: the rocks test went from 246,862 draws to 7,747 for the same clusters.
- Setting `rendering/gpu_driven/cluster_culling` (per frame), benches `--no-clusters` (rocks, grass, plants),
  `BERLENGA_MM_CULL_STATS=1` prints `MM_CLUSTERS jobs= clusters= kept= draws=`.

Measured on lavapipe (synthetic: 256 rocks of 37k triangles in a MultiMesh, lone rocks plain, stretched, mirrored,
double-sided and wind-moved, shadows): frames bit-identical on and off, with and without the motion pass (FSR 2),
with LOD bands starting at a clustered level, and the step 3b LOD scene unchanged. 80.7% of record x clusters kept in
that scene (most of the field in view); the gain grows with big meshes partly in view or behind relief, and with the
shadow cascades, which the PC A/B measures.

Not yet: the meshlets are built on the render thread when the surface is made (the Mega Geometry branch builds its
own on a worker at mesh_add_surface: the two should share one set once both are on main); shadow cascades test
clusters against the cascade only (no receiver mask yet); two-pass occlusion (Nanite) instead of the motion pass only.

### Step 5b: colour-pass occlusion (built; the visibility buffer follows, Paulo chose both)

Researched 6 Dec. A visibility buffer (Burns and Hunt 2013; Nanite's GPU-driven materials, GDC 2024) shades each
pixel once and drops quad overdraw, but Forward+ already shades each pixel once behind its depth prepass, and every
Godot material would have to compile into a per-pixel resolve. The 2026 measurements found no general win: a
WebGPU spike (cinevva, May 2026) won 25% at 50k grass instances and lost 44% at 200k (random per-instance reads in
the resolve); a 2026 survey (praxis issue 45, M4 Pro, 2560x1440) kept deferred and visibility buffer within 16% of
forward up to 4.6M triangles. No 2026 SIGGRAPH Advances talk covers it. What our profile shows is vertex work (the
bamboo motion pass), so the step culls vertex work instead.

The camera's opaque list feeds both the prepass and the colour pass. Its instance and cluster jobs now run twice:
for the prepass against the frustum, then after the prepass against its depth pyramid (step 2b's, built only when
there is a prepass and no MSAA) with their counts started over, so the colour pass and anything after it in the
frame draw only what the prepass's depth does not hide (the second phase of Haar and Aaltonen's and Nanite's two-pass
scheme, with the current frame's depth). Hidden instances fail the depth test anyway: frames bit-identical on and off
on lavapipe (wall test: 926 to 887 rocks, 80.7% to 69.6% of record x clusters; FSR 2 motion pass, LOD bands and the
3b LOD scene unchanged). Setting `rendering/gpu_driven/color_pass_occlusion`, benches `--no-color-occlusion`.

### Step 5c: cluster LOD hierarchy for big meshes (built)

Discrete LODs pick one level for a whole mesh by its nearest point: a cliff or a long rock face is either fine
everywhere or coarse everywhere. Nanite's answer (Karis, Stubbe, Wihlidal 2021) is a DAG of clusters: groups of
clusters simplified together with their shared borders locked, level after level, and a per-cluster cut by projected
error. meshoptimizer's clusterlod (Kapoulkine, "Billions of triangles in minutes", Sep 2025; used by NVIDIA's
vk_lod_clusters, the RTX Mega Geometry sample) builds that DAG; it is vendored as
thirdparty/meshoptimizer/clusterlod.h at the same commit as meshoptimizer.

- Surfaces with clusters (5a) build the hierarchy instead of one cluster set per LOD (setting
  `rendering/gpu_driven/cluster_lod`, read when the surface is made): 128-triangle clusters, groups of 16, regular
  attribute-aware simplification only (normals weighted 0.5; permissive and sloppy modes would cross UV seams), all
  levels in one index buffer over the original vertices. Each table row (now 112 bytes) carries the cluster's own
  group bounds and error and those of the finer group it came from.
- The cluster pass draws a cluster when its own group's error is over the threshold and the finer group's is not,
  both projected the way Godot's mesh LOD projects (error x scale over distance x LOD multiplier, against the
  viewport's mesh LOD threshold), from the main camera in every view so shadows and camera match. One band per
  MultiMesh: the hierarchy covers every LOD.
- The hierarchy's error is geometric deviation, stricter than the discrete LODs' edge length, so its threshold is
  the viewport's times `rendering/gpu_driven/cluster_lod_threshold_scale` (0.25). Measured on lavapipe against the
  full mesh (threshold 0), worst 256 px crop, no TAA: rocks 36.9 dB with the hierarchy vs 32.4 dB with discrete LODs
  at the default threshold, drawing 4.3k of the 247k clusters the full mesh draws; spheres 31.0 vs 25.7 dB. At
  threshold 0 the hierarchy is bit-identical to the full mesh. Path tracing keeps the full mesh (Mega Geometry
  builds its own cluster BLASes; sharing this hierarchy with them is the next joint step).
- A mesh's parts (`mesh_set_parts()`: a tree's leaf shoots) never use the hierarchy, beside a single instance as under a
  MultiMesh's records. Its error holds per copy, so a shoot a few pixels wide may lose all its area inside the bound, and
  a tree of thousands of them goes bare (a lone spruce at 300 m kept 0% of its needle pixels, 99% with the parts' own
  levels, which are made to keep area).
- Both cluster builds (hierarchy and per-level sets) run on a WorkerThreadPool task from mesh_add_surface; the
  renderer attaches finished ones once per frame (MeshStorage::process_cluster_builds()), the surface drawing whole
  until then. A vertex region update drops the surface's clusters (moved vertices would leave their bounds behind).
- Not yet: no BVH over the groups (every cluster of every record in view is tested,
  see "Batched clusters" below; vk_lod_clusters' traversal is the way past it).

### Step 5e: two-phase occlusion for the depth prepass (built)

Until now the camera's prepass drew every GPU-culled MultiMesh record and cluster in the frustum; only the colour
pass (5b) and the motion pass (2b) skipped what the prepass hid. The prepass now runs in two phases, the scheme of
Nanite (Karis, SIGGRAPH 2021), Unity 6's GPU occlusion culling and the mesh-shader path on the Mega Geometry branch
(1c2ca0d4, whose phase variable this mirrors so the two merge into one):

- Phase 1: the opaque list's instance jobs (flag 8) and cluster jobs (flag 4) also cull against last frame's depth
  pyramid of the same render buffers, seen from the camera that built it (DepthPyramid.view_projection, so no
  motion vectors are needed). Each instance job lists the records it hid (a count then the records, in the list
  buffer); each cluster job sets a bit per record slot x cluster it drew.
  Both regions start at 0. They are taken from the list buffer's end, so one clear covers all jobs' (a clear per job
  put a barrier between every two: 864 graph levels a frame with a thousand MultiMeshes, 42 with one clear).
- The pyramid is rebuilt from phase 1's depth. Phase 2 re-tests the listed records against it and appends those that
  show after phase 1's records (the counters as phase 1 left them are copied, and a second half of the indirect
  commands draws the appended range); the cluster jobs re-run over all records, phase 1's and the appended, and keep
  the pairs that show and phase 1 did not draw. Phase 2 redraws only those elements, loading the depth.
- The pyramid is rebuilt once more; the colour pass's re-cull (5b) then rebuilds the lists for the colour pass, and
  the next frame's phase 1 reads this pyramid.

The prepass depth is exactly the one-phase depth (everything visible now is drawn in one of the two phases), so frames
do not change. Used when the colour-pass re-cull runs (it must: phase 2 leaves the cluster commands on its own
pairs), one view, no MSAA, full render region, and last frame's pyramid has this size. Setting
`rendering/gpu_driven/prepass_occlusion` (per frame), benches `--no-prepass-occlusion`, test env
`BERLENGA_PREPASS_SKIP_PHASE2=1` (draws phase 1 only, to show what it hid).

Lavapipe (/tmp/clustertest, a wall moving every frame, or the camera turning every frame): on vs off bit-identical
with MultiMesh rocks, lone cluster meshes, discrete LOD bands, FSR 2 and with clusters off; skipping phase 2 changes
152 to 2,201 pixels, so phase 1 does hide records and clusters and phase 2 restores them.

### Step 5f: shadow casters culled to the camera's receivers (built)

The directional cascades drew every GPU-culled record inside the cascade's frustum, though most of a field's shadows
fall on ground the camera does not see (behind hills, walls, other plants). The CPU already drops whole instances
this way from receiver boxes (`_cull_hidden_shadow_casters()`); a MultiMesh field is one instance, so it never
dropped. Now each record is tested on the GPU against a receiver mask (Bittner, Mattausch, Silvennoinen and Wimmer,
"Shadow Caster Culling for Efficient Shadow Mapping", I3D 2011; Unreal 5.7/5.8 virtual shadow maps,
`r.Shadow.Virtual.UseReceiverMaskDirectional`, which also masks only uncached pages):

- After the prepass, `shadow_receiver_mask.glsl` projects every depth pixel whose view depth falls in a masked
  cascade's range (with the split before it, which blends into it) into a 128 x 128 grid over that cascade, keeping
  the deepest point seen from the light per cell (atomicMax on an orderable uint). Transparent surfaces write no
  depth, so the alpha and OIT lists' owners add their boxes (more than 1,024: no masks that frame).
- `multimesh_cull.glsl` keeps a record when some cell under its footprint, grown by the soft shadows' search and one
  cell (filter, normal offset, texel rounding), holds a point at least as deep as the record's nearest point to the
  light. Cluster jobs read the instance job's list, so their records follow.
- PR 443's rule: a cascade kept from earlier frames serves receivers this frame's camera may not see, so only
  cascades drawn for this frame alone mask all casters; cached cascades mask only what moves (the part drawn over
  the cache every frame). Never with every-other-frame cascades, volumetric fog (it reads shadows along the view
  rays), path tracing, MSAA, reflection probes or several views (as the CPU mask and the pyramid).

Setting `rendering/gpu_driven/shadow_receiver_mask` (per frame, needs `cull_hidden_casters`), benches
`--no-shadow-receiver-mask`.

Lavapipe (/tmp/clustertest): on vs off bit-identical behind a wall, wall and camera moving every frame, MultiMesh
moving every frame (cached far cascades), MSAA, reflection probe, FSR 2 with a resize, no shadows, and a glass pane
over the sky catching the shadows of rocks out of view. Records drawn over all jobs 887 -> 418 (wall), 911 -> 428
(moving). The glass case proves the boxes matter: without them 181 more rock records drop and 20,958 pixels change.

### Step 5g: motion bounds for cached sun shadows (built, with PR 448)

Measured on the 4090 (tier 1, 7 Dec 2026): the meadow's sun shadows cost about 12 ms of a 75 ms raster frame, and
neither the receiver mask nor cached cascades (PR 448) cut it, because every swaying plant uses TIME and so counts as
moving in every cascade, every frame. Unreal's virtual shadow maps meet the same problem with "World Position Offset
Disable Distance" and their cache invalidation per WPO-animated primitive: past a distance the sway stops mattering
for the shadow, so the caster may be cached. Here the test is exact instead of a distance: PR 448 caches a caster that
only its material moves when four times its declared bound is under the cascade's texel (two frames' motion under
half a texel).

This side gives the bound and says when something other than the wind bends the plants:
- `WeatherMap3D.get_wind_speed_bound()`: the fastest cell's mean wind plus three standard deviations of the gusts and
  of the gust patches (added, not combined), plus the fastest vortex's swirl.
- GrassField3D tiles and rings: `get_bend_bounds(that speed).offset`; plant cells of a VegetationField3D:
  `PlantGenerator.get_bend_bounds(mesh, speed).offset` times the cell's largest record scale. Both step up at once and
  down only after a fifth's drop, checked twice a second, because a new bound redraws the caster's pages.
- Without a weather map or with a snowpack (it presses without saying where), the hard caps, which hold for any press.
- A trample map upload (GrassField3D's or ContactTrample's) bumps every tile and pressable plant cell under the texels
  it changed; a rewritten grass state texture (mowing, crop plots and stages, grazing, lodging, floods, burns) bumps
  all of that field's tiles.
- Materials with an `instance_state()` count as animated, like TIME, since their vertex() reads a state written every
  frame.

The calls go through the node's property and method by name, so this branch builds without PR 448 and does nothing
until both are in.

### Step 5h: shadow-only blade LODs (built)

What remained after 5g (PR 448 owner, 7 Dec): in the meadow the bound never lets grass cache (cascade texels about
3 to 8 cm against the 1.2 to 3.3 m it needs), and the cost is the grass drawn into cascades 1 and 2 every frame
(about 1.1 M and 0.87 M triangles on the 4090 shot).

Research (newest first):
- Guild Wars 2: Visions of Eternity (Oct 2025) added screen-space shadows for "fine details on things like grass"
  next to its shadow maps.
- Unreal 5.7 (Nov 2025): Virtual Shadow Map docs advise contact shadows alone as "a sufficient substitute for high
  resolution shadow maps" for grass, WPO switched off with distance, and LODs that drop WPO materials where the motion
  no longer shows. Nanite Foliage (experimental) renders far foliage as voxels and VSM receiver masks are on by default.
- Assassin's Creed Shadows (SIGGRAPH 2025 Advances): low LODs for vegetation in the ray tracing scene, small plants
  culled from it, no vertex animation there; nothing on grass in its shadow maps.
- Ghost of Yotei (PlayStation Blog, Oct 2025): double the grass of Tsushima, nothing published on its shadows.
- No 2025-2026 paper or talk gives a shadow-specific grass LOD. Background: Fortnite's VSM post (2023) kept grass out
  of shadow maps on contact shadows (art direction wanted softer, controllable grass shadows) and clamps Nanite LOD
  in shadow passes; Horizon Zero Dawn's vegetation (GDC 2018) draws shadow-caster meshes apart from the visual LODs,
  at fixed LOD distances per cascade.

Built: the shadow-caster LOD, with the error bound per cascade, so nothing changes that a texel can show.
- GrassField3D gives its plain blade mesh a shadow mesh: the same vertices, index LODs with rows dropped. Each LOD is
  keyed by its silhouette error, the largest distance from a full blade's vertex to the coarse blade's edge, over every
  lean the shader can give (up to the 1.45 rad cap, a trampled blade), the arch, the tallest blade at its widest.
- The forward renderer uses a shadow mesh with a custom vertex() material when it only differs in its indices (same
  format and vertex count), and a shadow pass takes the shadow mesh's own LODs (render list and MultiMesh cull bands).
  With rendering/mesh_lod/lod_change/shadow_texel_lod each cascade takes the coarsest LOD whose error is within one
  of its texels: the rule the camera's mesh LOD uses with pixels.
- The camera, its depth prepass (LOD 0 of the same vertices) and the path tracer draw the full blade.
- `GrassField3D.shadow_lods` (on); grass bench `--no-shadow-lods` for the A/B.

Cloud, grass bench, still meadow (`--wind=0,0 --raster --frames=14`, 960x540, BERLENGA_MM_CULL_STATS=1):

| View | Off (ktris) | On (ktris) |
|---|---|---|
| shadow0 | 503 | 452 |
| shadow1 | 1,354 | 661 |
| shadow2 | 871 | 386 |
| camera | 1,657 | 1,657 |

Frame PSNR 57.9 dB, worst 256 px tile 53.3 dB (gate 45). Not taken: contact shadows in place of grass in the cascades
(the Unreal/Fortnite route) changes the look, so it would need Paulo's call; per-cascade thinning of the blades that
keeps their covered area (Ghost of Tsushima's distance thinning applied per texel) was tried and left out: at the
meadow's texels it changes which texels a blade covers, a different noise, not a bounded error.

### The motion pass: what it is and what it costs (8 Dec, cloud)

Godot's "Render Motion Pass" is not an extra pass. With upscaling, every surface that moves (anything animated in
`vertex()`: all wind foliage) leaves the opaque colour pass (`color_pass_inclusion_mask`) and is shaded in full in this
pass, with the motion vector target bound; static pixels get their motion from the camera. It is the base-pass form of
Unreal's `r.VelocityOutputPass` (1: velocity in the base pass; Unreal's default 0 writes it in the depth pass) and what
Helio's GPU-driven foliage (Aug 2026) does: velocity in the main foliage raster with the wind evaluated twice. So the
15 to 21 ms on the 7 Dec 4090 meadow is the wind plants' colour pass, and the only motion-vector-specific work in it is
the second `vertex()` call, which step 3g removes.

Lavapipe pipeline statistics (grass bench, 640x360 at 0.75 with FSR2 so the pass runs, RD_PIPELINE_STATS=1): the
motion pass runs 4.35 M vertex invocations, 2.15 M rasterised triangles and 61 k fragment invocations; the depth
prepass about the same vertex work (4.9 M) for 310 k fragments. About 35 triangles per covered pixel: the pass is
vertex-bound on lavapipe, and at the 4090's 1080p internal size still about 4 vertex calls per fragment. The 4090 split
(`next-batch-motion-diag.md`, vertex-only mode) on a build with 3d, 3f and 3g decides the next cut.

Tried and not kept: camera LODs for blades (5h's silhouette-error rows on the blade mesh itself, picked per blade by
the mesh LOD rule). With a 1 px error the still meadow fell to 35.3 dB (worst tile 30.4): a far blade is thinner than a
pixel, so a sub-pixel move of its edge flips whole pixels, a different noise rather than a bounded error (as 5h's
per-cascade thinning). At a quarter pixel the frames are identical because no blade within the grass range qualifies
(4 segment blades, a few cm of error). Patch kept in fork/patches/grass-camera-lods-5i-rejected.patch.

### Step 5j: the visible-record filter (built, 8 Dec)

The motion pass is vertex-bound on far grass (above), so the cut must drop whole records before the vertex stage,
not pixels after it. What current engines do there:

- Shade only what a visibility prepass kept. Horizon Forbidden West draws its foliage into a visibility buffer
  pre-pass and shades from it in compute (Guerrilla, "Adventures with Deferred Texturing in Horizon Forbidden West",
  GDC 2022); Nanite shades from its visibility buffer the same way (Karis et al. 2021). The depth-prepass form of the
  same rule is what the cinevva survey of foliage overdraw (May 2026) finds in Unreal, Frostbite and Decima.
- Cull per instance and cluster in compute before one indirect draw (Haar and Aaltonen 2015; Wihlidal 2016): already
  steps 2, 2b and 5a here. Their test is a box against a depth pyramid, which keeps any blade whose box reaches past
  the farthest depth of its footprint: in a sward almost every far box does.
- Raster sub-pixel triangles in compute (Nanite's software rasterizer). It changes how every blade is drawn and
  shaded, so it is the visibility buffer's question (below), not a cut that keeps the frame exact.
- Ghost of Yotei (Sucker Punch, PlayStation Blog, Oct 2025): compute jobs occlusion-cull, allocate and fill the draw
  records, at instance level (the table above); nothing newer is published on its grass.

Built: the camera's prepass, when it already writes normals and roughness, also writes triangle IDs (the
`MODE_VISIBILITY_IDS` version). A GPU-culled record's ID carries its key: its job's list offset plus the record. A
compute pass over the IDs then sets a bit per key that some pixel kept. After the prepass, the opaque jobs' re-cull and
the motion jobs add a record to their lists only when its bit is set: the record of the opaque job each surface drew
from in the prepass. A record whose every fragment lost the prepass's depth test would lose the colour or motion
pass's test too, so the frame does not change. Ties at exactly equal depth are the only case where it could, and the
lavapipe frames show none. A job is filtered only when every element drawing from it on both sides is in the prepass,
draws its records whole (no cluster draws) and is opaque. Alpha and OIT draws, shadows, MSAA, VoxelGI, several views and
reflection probes are left as they were. Setting `rendering/gpu_driven/visible_record_filter` (on, read every frame).
The bench flag is `--no-visible-record-filter` (grass, plants, landscape, rocks). The grass bench takes
`GRASS_DIAG=ssao,fsr2` for the check.

Lavapipe, grass bench, 640x360, FSR 2 at half scale, SSAO, wind 7 m/s, `--fixed-fps 30`: the motion pass draws
13,592 records and 53 k triangles instead of 258,608 and 1,423 k (-96%), and the frames are byte-identical. With no
normal-roughness prepass (no SSAO, SSR, SSIL or SDFGI) the filter stays off: forcing that prepass for the IDs costs a
target the colour pass may outweigh, which the PC line measures before any such switch.

### Step 5k: draw blocks, fewer and larger plant draws (built, 8 Dec)

The 4090 trace of the meadow raster frame (Nsight, 8 Dec) put the motion pass at 11.1 ms for 3,040 draws at 30% SM
with warps absent 91% of the time, and "Instance State" at 2.2 ms (3.3 ms path traced) at 3% SM: many tiny draws and
dispatches, not shading. They came from VegetationField3D. Its tiles are small where the scene asks for them (4 m in
the grass bench, 8 m in the landscape) and each tile drew a MultiMesh per species, variant and form: thousands of
MultiMeshes of 1 to 9 plants. Below 64 records (MM_CULL_MIN_INSTANCES) the renderer gives a MultiMesh no GPU cull, no
per-record LOD, ranges or visible-record filter, and one in a fade margin went to the alpha-blended pass; each also cost
an instance_state() dispatch.

What engines do: Unity 6's GPU Resident Drawer draws every renderer with the same mesh and material variant as one
instanced draw (the "Hybrid Batch Group" in its frame debugger; Unity 6.6 manual, "GPU Resident Drawer performance").
Unreal keeps instances in one GPU scene and merges mesh draw commands that match (dynamic instancing), and its foliage
and PCG partition instances into grid cells sized for culling, not for placement. Here the per-record work the GPU
already does (steps 2, 3b and 4) is what made the small cells unnecessary: they existed because Godot measures
visibility ranges and LOD to a whole MultiMesh.

Built: while rasterized, a streamed (or placed-once) tile that would be one cell adds its records to a block instead,
one MultiMesh per species, variant and form for every `draw_block_size` metres (32, rounded to whole tiles). A block
with fewer than 64 records is drawn in its parent (4 x 4 blocks) together with its sparse siblings, so a sparse species
still gets few draws. A block is rebuilt as a new MultiMesh when its tiles change (a refilled buffer would give records
another's previous transform for one frame's motion vectors). Kept in cells: species that swap near and far forms
(below), near meshes on demand (built by the far cell's centre), crown hulls, heavy meshes (a cell picks their LOD by
its nearest point), and everything under the path tracer, whose merged BLASes are sized by the cells (switching path
tracing recommits the tiles). (Swap, on-demand, hull and heavy species joined the blocks on 23 Dec: docs/ideas/tree-draw-blocks.md.) Blocks only while `rendering/gpu_driven/multimesh_culling`, `multimesh_lod` and
`multimesh_visibility_range` are on. Property `VegetationField3D.draw_block_size` (0: off); bench flag
`--no-draw-blocks` (grass).

Lavapipe, grass bamboo shot (640x360, FSR 2 so the motion pass runs, wind 7 m/s, `--fixed-fps 30`), last frame:

| Pass | Cells (draws) | Blocks (draws) |
| --- | --- | --- |
| Depth prepass | 2,417 | 1,448 |
| Motion pass | 2,061 | 1,092 |
| Shadow cascade 0 | 1,031 | 699 |

The frame is not byte-identical: records now take LOD and range per plant instead of per 4 m cell (worst tile 37.9 dB
against the cells). Judged against the same shot with mesh LOD off (`GRASS_DIAG=nolod`, full detail), the blocks are
as close as the cells: worst tile 24.55 dB against 24.42. With the swap species in blocks too the draws fell further
(motion 806) but their near shrubs moved off the full-detail frame (20.0 dB), so they stay in cells.

Why (found 8 Dec, vegetation owner's review): with every plant held in its near form (test switch
`BERLENGA_NEAR_ALL`, no swap anywhere), blocks that hold the swap species match the cells to 47.96 dB worst tile (52.7
whole frame). The gap is therefore only where each plant changes form. A cell under 64 records is faded whole by the
CPU, at its 4 m tile's centre, while a block swaps each plant on the GPU at the plant's own distance (step 4). The
block is closer to `near_range` as authored, but it is a different frame, so taking the swap species into blocks is a
look call for the vegetation owner. It is not a loss in the blocks. (Taken on 23 Dec, for the swap at each plant's own
distance: docs/ideas/tree-draw-blocks.md.)

Moving camera: the main thread rebuilds a block (32 m) or a parent (128 m) MultiMesh when one of its tiles changes.
The grass bench's walking camera (`--far-grass --dolly`) prints `VEG_DOLLY stream_ms blocks_ms block_nodes` per frame
(`VegetationField3D.get_stream_frame_stats()`) for an on/off comparison, average and worst frames.

### Step 5m: few but heavy records get a cull job too (23 Dec)

Heavy meshes and near/far swap species stay in 4 m cells (step 5k), so a bamboo grove's culms are MultiMeshes of a few
records each: tens of thousands of triangles a culm, hundreds of thousands with its instanced twigs. Under 64 records
they got no job, so every culm of a cell in view was drawn, at the level of detail of the cell's nearest point, with no
frustum, occlusion or per-record LOD test. The 64 counted records and ignored what a record weighs.

Engines with GPU scenes test every instance: Capcom's RE Engine culls each instance against the frustum and a depth
pyramid in two phases before its clusters, with no minimum count (REAC 2025), as do Unreal's and Unity's (step 5k).
Here a job costs the same whatever it draws, so a MultiMesh now gets one with 64 records, or when its draw holds at
least `rendering/gpu_driven/multimesh_culling_min_triangles` (4096) triangles: index count at its LOD x records x part
records. Its visibility range still fades it whole (`_mm_cull_record_ranges()` and `_visibility_record_slack()` keep 64),
so the near/far swap frame does not change. Per-record LOD does change: a record takes the level a lone instance would.

Lavapipe, grass bamboo shot (960x540, raster, wind 7 m/s, with PR 686), camera view, one launch, setting off then on
(`BERLENGA_MM_CULL_STATS=1`, which now counts part records and prints `MM_UNCUT_VIEW`: what draws without a job):

| Camera MultiMesh triangles | Off | On |
| --- | --- | --- |
| Without a job (draws) | 41.9 M (7,232) | 3.0 M (4,328) |
| Kept by jobs | 2.2 M | 25.8 M |

35% fewer in all. The depth prepass took 38 to 41 s either way, so lavapipe shows no gain in time; the 4090 on/off
decides. A 100-culm grove of 4-culm cells, still: 0.47% of pixels differ by more than 8 levels off to on; against the
same culms as lone mesh instances, 0.83% differ with it off and 0.36% with it on.

### Step 5l: no cut-outs in the colour pass after the prepass (built, 8 Dec)

UE 5.8 turns on "masked materials only in the early Z pass" by default. Our opaque colour pass already tests depth
EQUAL with no depth writes after the prepass. A pixel the prepass cut out (alpha scissor or alpha hash, or a record's
crossfade dither from step 4) fails that test anyway, so the colour pass need not run the test or the dither again. A
specialisation bit (`color_after_prepass`) drops those discards in opaque and motion colour pipelines. It stays off
where alpha antialiasing needs the alpha, and user `discard`s are kept. On the 4090, early Z already holds with discard
when depth writes are off, so the gain is the skipped alpha and dither work. That is small for plants and grass, which
have no alpha test. Setting `rendering/gpu_driven/color_pass_skip_cutout` (on), bench `--no-color-skip-cutout`.

### Step 3h: the prepass writes the motion vectors (built, 8 Dec)

UE's `r.VelocityOutputPass 0` writes velocity in the depth pass, split into a phase without velocity and a phase
with it. HDRP and Bevy do the same. Here the prepass draws the still surfaces first, then the moving ones (those the
motion pass drew) with the velocity buffer attached, which that second phase clears. The moving surfaces then shade
in the opaque colour pass, and there is no motion pass.

The motion pass was the wind plants' whole colour pass, so their shading moves rather than goes away. The saving is
one pass, the velocity target bandwidth in colour, and the colour pass no longer runs `vertex()` twice for them
(step 3g's one call now happens in the cheaper prepass).

Implementation:
- Prepass shader versions with `MOTION_VECTORS` (depth, normal-roughness, normal-roughness + IDs, each with an
  ubershader) in their own group.
- The velocity attachment sits after the version's own outputs (`MOTION_VECTOR_LOCATION`).
- Framebuffers `DEPTH_FB_*_MOTION`.
- The element filter `prepass_motion_filter`. Two-phase occlusion's phase 2 runs both prepass phases too.

Limits: one view, no MSAA, not with the VoxelGI prepass or MetalFX (its own velocity store). Setting
`rendering/gpu_driven/prepass_motion_vectors` (on), bench `--no-prepass-motion`.

### Step 3i: the colour pass writes the plants' motion vectors (built, 24 Dec)

Unreal's `r.VelocityOutputPass 1` writes velocity in the base pass. Step 3h chose the prepass because the colour pass drew
every plant again. Since step 5j the colour pass draws only the records a prepass pixel kept, so last frame's pose is
worked out for those alone and the prepass has one pose a vertex instead of two.

- MultiMeshes whose `vertex()` moves them only; everything else that moves stays in step 3h. The prepass draws them with
  the still surfaces. After the opaque colour pass they draw their colour with the velocity attachment, at equal depth.
- Off when something reads motion vectors before the colour pass: the ray-traced GI's denoiser, a compositor effect.
- Meadow, 1280x720: the colour pass draws 5.0 of the depth pass's 12.0 million triangles (without the plants drawn by
  clusters). A vertex with both poses is 2,145 (bamboo) and 1,948 (leaves) instructions, with one about 1,200.
- Setting `rendering/gpu_driven/color_pass_motion_vectors` (on), bench `--no-color-motion`; counters `motion_in_prepass`
  and `motion_in_color` (surfaces).
- An FSR 2 picture with a moving camera is the same to the bit, on and off. No GPU time yet.

### Batched compute: one dispatch per pass (built, 9 Dec)

The 4090 meadow profile showed about 1,110 Instance State dispatches and about 420 MultiMesh cull dispatches per pass,
each about 2 us with a few hundred records, the GPU mostly idle between them. The fix is the job table the Vulkanised
2026 GPU-driven talks describe: one dispatch over all jobs, each job starting on its own 64-thread workgroup, a
workgroup finding its job by a binary search over the jobs' first workgroups, and each MultiMesh's records and states
reached by buffer device address instead of a descriptor set bound per job. The frame graph still sees those buffers:
`RD::compute_list_add_buffer_usage()` declares each buffer the dispatch reaches by address.

- Instance State: one dispatch per material (`rendering/gpu_driven/instance_state_batched`, bench
  `--no-instance-state-batched`). Cloud bamboo: 605 jobs in 53 dispatches, frame byte-identical.
- MultiMesh culls: every run (a view's first cull, the colour pass's re-cull, both prepass phases, all shadow views) in
  one dispatch (`rendering/gpu_driven/multimesh_cull_batched`, bench `--no-mm-cull-batched`; `multimesh_cull.glsl`
  variant `MM_CULL_BATCHED`, table at set 0 binding 13). Cloud bamboo: 942 jobs in 4 dispatches (was 942), frame
  byte-identical. `BERLENGA_MM_CULL_STATS=1` prints `MM_CULL_DISPATCH jobs= dispatches= batch_entries=`.

Both fall back to one dispatch per job without buffer device addresses.

Loads through a device address have no robust access, and a compiler may run a load ahead of the branch that guards
it: llvmpipe did, and read a MultiMesh without instance state at address 0 (a crash in the vegetation bench's first
3D frame). So the cull never gets a null address (a small dummy buffer stands in), and every index it loads through
an address is clamped to the buffer's size, which the job table carries.

### Batched clusters: only the copies that are left (built, 24 Dec)

On the 4090 the four plant tests ("MultiMesh Cull", its phase 2, its shadow and its occlusion run) took 4.3 ms of the raster
valley at walking height, with half as many copies as the slope and the same time. Counted in the cloud with the bench's own
flags and default settings: 449,000 copies a run, but 23.3 million pairs of a copy and a cluster, over 243 dispatches.
Each cluster job started a thread for every copy of its MultiMesh times every cluster, and the thread left at once where the
instance cull had dropped its copy: 22,782 of 22,933 copies (trees all round, few of them in view).

Engines put a list between the two culls. Nanite's instance cull writes candidate clusters that the cluster cull is
dispatched over (Karis 2021); Capcom's RE Engine replaced a fixed split of each instance by a ring of jobs, because
"distant HLODs had many clusters, while foliage had only few" (REAC 2025, 0.945 to 0.4 ms on PS5). Here the instance jobs'
own lists hold the copies that are left, so what was missing is the dispatch over them:

- `MODE_CLUSTER_SETUP`, one workgroup: per cluster job the copies kept (its instance job's counter) times its clusters, a
  running sum of the workgroups they take, and the indirect dispatch. `MODE_CLUSTER` then runs once for all jobs, a
  workgroup finding its job by a binary search, records and cluster tables read by address (as the batched instance cull).
  `MODE_CLUSTER_FILL` is one dispatch too.
- Setting `rendering/gpu_driven/cluster_culling_batched` (every frame, on). Without buffer device addresses: as before.
- Reach on the valley floor, default settings: all 275 cluster jobs in the batches, none alone; 23,345,249 pairs of the camera's
  become 248,156, and the clusters kept (272,974) and drawn (137,661) are the same. With gorse in shared parts (changelog
  "gorse"), which are no longer clusters, a whole frame has 7,316,075 pairs and tests 79,552 of them, in 3 dispatches for 569;
  21,162 clusters kept on and off. `get_perf_feature_counters()` has `cluster_jobs_tested`, `cluster_jobs_batched`, `cluster_pairs` and
  `cluster_pairs_tested`, summed over the frame's runs.
- The sentinels' own views (cloud counts): the meadow 9,312,174 pairs to 69,888; the valley's usual high view 68,775 to 74,880 (whole
  workgroups), so nothing to win there. `tools/perf_reach.json` holds both.
- Not timed on a graphics card yet. No tree over the groups of a hierarchy: with the dropped copies gone, few pairs are left.

### Draw blocks: per-tile slot ranges (built, 9 Dec)

Walking at 0.3 m a frame, draw blocks rebuilt about 77 block MultiMeshes a frame. A tile commits again whenever the
camera nears it enough to need more of a species' tail (its kept rank grows by 1.3), and each commit rebuilt its whole
32 m block. That cost the main thread +1.8 ms on average over cells.

Each block's MultiMesh now holds a fixed slot range per member (one tile's records of the species, variant and form),
the way Unreal's GPU Scene and Frostbite keep per-primitive slots:
- A member gets 1.5 x its records, so the tile's next, larger commit usually fits its own range.
- The block keeps a quarter spare, at least 64 slots, so a block is always culled, faded and LODed per record.
- A tile that commits again or leaves rewrites only its range, through the new `RenderingServer.multimesh_set_buffer_range()`.
  The range writes both motion-vector halves, so a slot reused by another plant shows no motion, and instance state's
  previous pose reads the same record.
- Unused slots hold hidden records: no extent, placed 10,000 km away, so every view's box and range test drops them.
- A sparse block (under 64 records) is one member of its parent's slotted MultiMesh in the same way.
- A member that fits no free range is drawn in a cell of its own, exactly as before blocks, until its block is rebuilt
  packed again. Rebuilds run within 1 ms of main-thread time per frame, oldest first, so there is never a hole.
- Still shots wait until no block is waiting.

Boned meshes (TreeWind3D rest records) are still built whole.

### Step 5m: leaves leave the draw where the shader has shrunk them away (built, 23 Dec)

A GPU trace of a bamboo meadow put most of the raster frame in the motion half of the depth prepass, with few vertex
warps in flight and the rasterizer idle: vertex work. A culm holds about 180,000 leaf triangles and drew nearly all of
them out to 90 m. The card reduction (SpeedTree's leaf reduction, Cook et al. 2007) shrinks a card of length L and rank r
to nothing at L x 935 / 4 x 1.1 / r, but the level without those cards only started where its simplification error fell
under a pixel, two to four times farther. In between, the shader worked out vertices of triangles with no area.

Each leaf level now carries the distance by which every card it leaves out is gone
(`RenderingServer.mesh_surface_set_lod_drop_distances()`), and Forward+ raster starts the level there. Levels in between
(a share of 0.71, 0.35 and 0.1375 of the cards) follow the shrinking more closely. Leaf triangles a culm draws at 1440p:
179,000 to 127,000 at 40 m, 98,000 at 50 m, 84,000 at 60 m, 59,000 at 80 m; nothing changes under about 30 m. A grove
from 28 to 95 m drew 17.9 M camera triangles before and 10.1 M after, with every pixel the same. Its shadow views drew
the same triangles either way: they use the shadow meshes, whose texel levels are already coarser.

Setting `rendering/mesh_lod/lod_change/shader_dropped_triangles`, on by default. The path tracer and Mobile do not use it.

Tried and dropped: tube levels for the twig stems (fewer sides and rings by error). The cluster hierarchy (step 5c) draws
a culm's 35,584 stem triangles as 14,963 at 40 m and 3,129 at 80 m, fewer than the tube levels kept there.

### Step 5n: no fallback code in the leaf shader (built, 23 Dec)

`vertex()` reads a plant's wind, ground, snow and fire from its instance state, and carries the code that works them out
per vertex for when no state was written. That test was per vertex, so every pipeline held both. The renderer knows the
answer when it records the draw: `_update_instance_states()` writes all of a MultiMesh's records, for this frame and the
last, or none. Only a recorded dispatch counts as written: a job can be gathered and still be skipped (its material's
uniforms not uploaded yet), and such a MultiMesh keeps the fallback for that frame. Specialization bit `instance_state_valid` makes `INSTANCE_STATE_VALID` a constant and the fallback compiles
out. Plant leaves, both poses, compiled for RDNA3 (`tools/rt_shader_stats`, static counts):

| Vertex shader | Instructions | Registers | Latency estimate |
| --- | --- | --- | --- |
| Depth with motion vectors, before | 8,355 | 96 | 8,016 |
| Depth with motion vectors, after | 1,288 | 60 | 3,431 |
| Larger variant, before | 8,538 | 108 | 7,748 |
| Larger variant, after | 1,542 | 72 | 3,182 |

Setting `rendering/gpu_driven/instance_state_specialization`, on by default, read every frame. The pictures are the same.
A lone mesh's parts and the path tracer keep the fallback. With `BERLENGA_MM_CULL_STATS=1` the line
`INSTANCE_STATE_DRAWS` counts the draws with and without a written state: a draw without one runs the long path.

A bamboo meadow showed 4,428 of 10,651 camera draws without a state (and 3,600 of 7,566 shadow draws): seven tree species
whose own mesh is plain wood, with the leaf shader only on their instanced shoots. A MultiMesh's state came only from a
material of the mesh itself. It now comes from the parts' material when the mesh has none and the parts share one shader;
where they share a shader but not a material, the first part's uniforms drive all of them, as with a mesh's own surfaces;
the meadow then has no draw without a state. The tree leaf shader is 3,551 instructions with the fallback, 622 without.

### The box a level is chosen by (24 Dec)

A record's level was chosen by the distance to its culling box. Plants in a field declare the farthest any effect may move
a vertex (`PlantGenerator.get_displacement_bound()`: 12.3 m for a 2.4 m silver grass, 7.2 m for a raspberry), and the cull
adds a third of the box's longest side. So a copy within some 25 m counted as at the camera and drew in full. The job now
carries a second box, the mesh's own without its motion, for the level alone; culling keeps the grown one.

Epic's Nanite Foliage page (Unreal Engine 5.7) names the same trap: an artist sets the largest offset for the worst case,
the bounds become overly conservative, and foliage moves to skinning, whose bounds follow the pose.

A field of 400 plants of four kinds at 3 to 60 m, 1080p: 1.37 to 0.16 million camera triangles, the sun's cascades 2.37 to
1.49 and 3.04 to 2.14. Against every triangle drawn the mean colour is within 0.08 of 255 and the leaf cover within 1%.

### The box a plant is culled by (24 Dec)

The same grown box kept hidden plants in the depth prepass: a silver grass 2.4 m tall was tested as a box 44.8 m wide, so
no hill or hedge hid it. The bound was the longest way one vertex can move, added on every side, and then a third more.

`PlantGenerator.get_pose_aabb()` holds the poses instead. A press or a wind turns an organ about its foot: laid down it
reaches as far out as it was tall, and never higher than it can stand. Two effects only happen far away, the leaf cards
that grow up to 2.8 times and the far scale of up to 1.6, so a copy nearer than 40 m, or than its range starts to thin, is
culled by a second box without them (`RenderingServer.mesh_set_motion_bounds()`), and a mesh that declares its boxes gets
no margin on top. The clusters of a mesh still grow by the longest move, which is now passed on its own.

A plant also follows the ground it stands on, and does so in metres whatever its own size, so that is no part of the
mesh's boxes: the cull adds it in world space (the bounds' `lift`: 3 m down, `GroundSurface3D.mud_max_depth`'s limit, 0.5 m
up), and the shader follows the ground no further than that. A cell's or a block's own box reaches as far.

| Width (m) | At rest | Before | Any distance | Near |
| --- | --- | --- | --- | --- |
| Silver grass | 1.9 | 44.8 | 9.7 | 4.7 |
| Jute raspberry | 2.3 | 29.5 | 9.0 | 5.6 |
| Bracken | 2.3 | 17.1 | 5.0 | 3.1 |
| Tufted hair-grass | 0.8 | 24.5 | 5.2 | 3.0 |

The boxes, for any distance and for 5, 10, 20 and 40 m, are worked out where the mesh is made and kept as its metadata:
the renderer has the vertices on the GPU only, and reading them back in a frame waits for it.

`docs/bench/plant_poses` replays the shader's pose on all 140 plants with random winds, presses, snow and distances and
fails when a vertex leaves its box: change it with the shader.

A field of 1,600 plants behind a wall: the picture is the same to the bit, the camera's triangles 602,000 to 383,000 after
the occlusion test, the sun's cascades 4.84 to 3.53 and 7.45 to 4.48 million (levels as of 24 Dec, bent poses too).

### The box a landscape's cluster is culled by (24 Dec)

The landscape draws its blocks by clusters, and its material eases relief in and out in `vertex()`. Nobody had said how far, so
each cluster's sphere grew by 0.33 of the block's longest side: 85 m on a block 256 m wide, more than the cluster itself. The
camera and the sun's cascades then kept clusters far outside their view and behind ridges.

`Landscape3D` now declares the way its vertices go (`RenderingServer.mesh_set_motion_bounds()`), as Unreal's Max World Position
Offset Displacement does for Nanite's clusters: 1 m for the skirt under `GroundSurface3D`'s patch and half a terracette's rise,
and on a block with cliffs the relief measured as the block is built and what is left of it as it eases back. The ground's one
material is an override, and a mesh declares for its own materials only; an instance that states its own motion
(`instance_geometry_set_motion_bound()`), as the landscape's do, now keeps the declaration under an override, in Forward+
and Mobile. Another material on the landscape gets the old margin, or none if it has no `vertex()`.

Counted in `docs/bench/landscape_edits` (`view.gd --raster --only-after --uplift=2`, cliffs, 480 x 270), thousand triangles after the cull:

| View | A third of the block | Declared |
| --- | --- | --- |
| Camera | 57 | 28 |
| Sun, its largest draw | 42 | 28 |
| Sun, the five others | 115 | 117 |

The valley's floor looking up a slope at default settings (`docs/bench/landscape`, 640 x 360), the last frames of each:

| | A third of the block | Declared |
| --- | --- | --- |
| Clusters kept, all views, a frame that draws one far cascade | 10,169 of 1.98 M | 6,937 of 1.92 M |
| Camera, thousand triangles | 374 to 377 | 293 |
| Sun, the far cascade whose turn it is | 484 | 185 |

No cluster job there guesses its margin (0 of 184), and `tools/perf_reach.json` fails the valley past 5%.

Mobile, the cliff scene: camera 83 to 60 thousand triangles, the sun's in the usual frame 124 to 113, the same picture to the bit.
On a machine with four cores the default pool has one low-priority worker, and a long shader compile kept the clusters from
being built for minutes: count with `threading/worker_pool/low_priority_thread_ratio=0.8` and more threads in override.cfg.

In the cliff scene the picture is the same to the bit. A view that covers its blocks whole gains nothing, and two grew by one or two thousand:
the blocks' boxes now hold the eased relief, so a few more blocks pass the coarse test.

`cluster_jobs_guessed` in the performance feature counters says how many cluster jobs still have the guessed margin.

### One call for all levels (24 Dec)

A culled MultiMesh draws each level of detail its records use with an indirect draw of its own, and before each came a bind,
as every level had its own index buffer. Walking through the valley (Forward+, defaults, 2560x1440) a frame drew 2,849
surfaces with 7,296 such commands, over the depth pass's two phases, the shadows and the two colour passes. Recording them
was 37% of the time the render thread spends on the view (cloud profile), and the render graph then handles each again.

**Known technique**: keep the meshes' indices in one buffer and send draws that differ only in their arguments as one
multi-draw indirect.

- **Bevy 0.16** (2025): a mesh allocator packs vertices and indices of many meshes into slabs, so that a bin of meshes is one
  multi-draw. Activision's Caldera scene went from 33.6 to 10.2 ms a frame with it and the rest of its GPU-driven path.
- **Unity 6.2** (2025): the levels of a mesh are ranges of its one index buffer (`MeshLodRange`), which the GPU Resident
  Drawer draws indirectly.

**Built**: a surface with levels makes one index buffer, the full mesh and then each level. The buffers per level stay, as
parts of it: `RenderingDevice::index_buffer_create_range()` makes an index buffer that has its own size and address in the
memory of another. So the path tracer, the clusters, the compute rasterizer and reads back see what they saw. A level's
command names its place through its first index. All of a MultiMesh's commands then go in one call.

- A level starts at a multiple of 128 indices, whatever the index format: the depth pass draws the same commands from the
  shadow mesh, which can have 16-bit indices where the full one has 32.
- Still a call per level: levels drawn by clusters (their count comes from the GPU), mesh parts and what the visibility
  resolve shades (push constants per level). These too no longer bind an index buffer per level.
- A surface whose indices can be written by itself (`mesh_surface_update_index_region()`, or its index buffer handed to a
  script) goes back to its levels' own buffers, as the render graph tracks writes to a part, not to the whole.
- Surfaces whose near levels stream from a file (Mobile) keep separate buffers, as do Direct3D 12 and Metal, whose drivers
  have no parts of buffers yet.

Setting `rendering/gpu_driven/multimesh_joined_draws`. Counters `cull_level_draws` (commands of draws with more than one
level) and `cull_level_draws_joined` (of those, sent in one call).

**Counted** (cloud, valley walk at 4 m/s, defaults): 4,300 to 5,100 of 4,530 to 5,460 level draws a frame go in joined calls,
93 to 95%; the rest are mesh parts. Standing before the plants have arrived: all of 4,478.
In the raster meadow: 2,369 of 11,757; the rest are mesh parts, which are drawn one by one.

**Processor time** (cloud, 2560x1440, graphics card's work left out, seven walks of the same 27 m in one launch, the setting on
and off in turn; medians, ms a frame):

| | on | off | on | off | on | off |
|---|---|---|---|---|---|---|
| Depth prepass, both phases | 3.44 | 4.09 | 3.42 | 4.17 | 3.53 | 4.14 |
| Opaque passes | 1.41 | 1.66 | 1.41 | 1.69 | 1.43 | 1.67 |
| Render graph, compile and record | 6.93 | 8.95 | 8.13 | 9.78 | 8.28 | 10.74 |

The driver's own time per call is not in these figures: the cloud run leaves the calls out. Not timed on the 4090 yet.

**Pictures**: `tools/raster_switches.py --only joined_draws` (Forward+) differs from the plain run no more than a second plain
run does; the same scene on Mobile is equal to the pixel. The validation layers report nothing.

Picture test: `tools/raster_switches.py --only joined_draws --min 45 -- --levels`. Its copies stand from 3 to 113 m away, so many
levels are drawn at once, and with every first index forced to 0 it falls to 15 dB. The default scene draws little but the
finest level and passes that broken build.

### Later: visibility buffer

Paulo chose both (6 Dec): after 5c, a visibility buffer for opaque standard, terrain and rock materials, custom
shaders staying forward, kept only if the PC A/B of the colour pass shows the gain (quad overdraw of small
triangles is where it pays).


## Path traced frames write only the states their captures read (24 Dec 2026)

A traced frame ran `instance_state()` for every MultiMesh in the ray list: 1.25 million records a frame in the bamboo meadow. Only two
things read a state there: the captures, which run `vertex()`, and what raster still draws over the traced view. Resting plants, cages and
the hit shaders don't. The pass now runs after the capture plan, for the owners of its requests and of those draws alone
(`RenderForwardClusteredPT::_update_captured_instance_states()`); a raster frame with ray traced lighting adds the captures its raster
passes did not cover. This is what engines with GPU scenes do by uploading only what a pass asks for.

- Meadow, walking, clocks running: 1,246,862 records a frame before, 135,988 after; `rt_captures_unposed` 0 of 2,107 captures. The pass and its
  gather fell from 9.3% to 1.6% of the main thread (cloud machine; not timed on the 4090, whose own time for the pass falls as well).
- A MultiMesh without a state works it out in `vertex()`, so a missed one would cost time, not a wrong picture.
- `BERLENGA_INSTANCE_STATE_ALL=1` writes them all again, to compare.
- Left: every MultiMesh still owns a state buffer (128 bytes a blade), also in a scene that is only path traced.

## Sources

- Epic Games, "Nanite Foliage", Unreal Engine 5.7 documentation, dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage
- NVIDIA, "Real-time Path Tracing of Massive Dynamic Foliage", ACM, doi.org/10.1145/3820021
- H. Gruen, "Ray Tracing Massive Amounts of Animated Geometry", HPG 2026 (GPUOpen)

- Sousa, "Vegetation Procedural Animation and Shading in Crysis", GPU Gems 3, ch. 16, 2007.
- Kandar, "Large Scale GPU-Based Skinning for Vegetation in Alan Wake 2", GDC 2024,
  media.gdcvault.com/gdc2024/Slides/GDC+slide+presentations/Kandar_Kiyavash_Large_Scale_GPU.pdf
- Epic Games, "Dynamic Wind for Nanite Foliage in Unreal Engine" (UE 5.7 docs),
  dev.epicgames.com/documentation/unreal-engine/dynamic-wind-for-nanite-foliage-in-unreal-engine
- Feeley, "Interactive Wind and Vegetation in God of War", GDC 2019, gdcvault.com/play/1026036
- Rockenbeck, "Blowing from the West: Simulating Wind in Ghost of Tsushima", GDC 2021, gdcvault.com/play/1027350
- Wohllaib, "Procedural Grass in Ghost of Tsushima", GDC 2021, gdcvault.com/play/1027214
- Bittner, Mattausch, Silvennoinen and Wimmer, "Shadow Caster Culling for Efficient Shadow Mapping", I3D 2011.
- Epic Games, "Virtual Shadow Maps in Unreal Engine" (UE 5.7 docs),
  dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine; receiver mask and cache
  overrides: forums.unrealengine.com/t/2729511
- Haar and Aaltonen, "GPU-Driven Rendering Pipelines", SIGGRAPH 2015 Advances,
  advances.realtimerendering.com/s2015/aaltonenhaar_siggraph2015_combined_final_footer_220dpi.pdf
- Wihlidal, "Optimizing the Graphics Pipeline with Compute", GDC 2016, gdcvault.com/play/1023109
- Karis, Stubbe, Wihlidal, "A Deep Dive into Nanite Virtualized Geometry", SIGGRAPH 2021 Advances.
- Sucker Punch, "Ghost of Yotei: tech deep dive", PlayStation Blog, 23 Oct 2025.
- Guerrilla, "Adventures with Deferred Texturing in Horizon Forbidden West", GDC 2022,
  guerrilla-games.com/read/adventures-with-deferred-texturing-in-horizon-forbidden-west
- cinevva, "How modern engines beat foliage overdraw", May 2026, app.cinevva.com/blog/2026-05-11-foliage-overdraw
- Brucks, "Octahedral Impostors", shaderbits.com, 2018.
- Kapoulkine, "Billions of triangles in minutes", Sep 2025, zeux.io/2025/09/30/billions-of-triangles-in-minutes/
- NVIDIA, vk_lod_clusters (RTX Mega Geometry sample), github.com/nvpro-samples/vk_lod_clusters
- Burns and Hunt, "The Visibility Buffer: A Cache-Friendly Approach to Deferred Shading", JCGT 2(2), 2013.
- Epic Games, "Nanite GPU Driven Materials", GDC 2024, media.gdcvault.com/gdc2024/Slides/GDC+slide+presentations/Nanite+GPU+Driven+Materials.pdf
- cinevva, "Building an open world in the browser, part 21: A faster renderer that wasn't faster", May 2026,
  app.cinevva.com/blog/2026-05-06-open-world-browser-part-21-visibility-buffer
- praxis, "State of the art: visibility and the GPU-driven main pass", issue 45, 2026, github.com/gariasf/praxis/issues/45
- SIGGRAPH 2026 Advances in Real-Time Rendering programme, advances.realtimerendering.com/s2026/index.html
- Guild Wars 2, "Tech Talk: Improved Shadow Technology Lands in Guild Wars 2: Visions of Eternity", 24 Oct 2025,
  guildwars2.com/news/improved-shadow-technology-lands-in-guild-wars-2-visions-of-eternity
- Ubisoft, "Raytracing the World of Assassin's Creed Shadows", SIGGRAPH 2025 Advances, advances.realtimerendering.com/s2025/
- Epic Games, "Virtual Shadow Maps in Fortnite Battle Royale Chapter 4", 2023,
  unrealengine.com/tech-blog/virtual-shadow-maps-in-fortnite-battle-royale-chapter-4
- Guerrilla, "Between Tech and Art: The Vegetation of Horizon Zero Dawn", GDC 2018.
- Jahrmann and Wimmer, "Responsive Real-Time Grass Rendering for General 3D Scenes", I3D 2017.
- Unity, "Motion vectors shader support" (URP, Unity 6.6 manual): Time-Based and Custom modes,
  docs.unity.com/en-us/engine/6000.6/manual/cameras/urp/motion-vectors/shader-support
- Epic Games, UMaterialExpressionMotionVectorWorldOffsetOutput (UE 5.7 API); forum "Motion Vector World Offset node is
  not working", forums.unrealengine.com/t/motion-vector-world-offset-node-is-not-working/2695444
- Epic forums, "How to use the Previous Frame Switch node?", forums.unrealengine.com/t/how-to-use-the-previous-frame-switch-node/392081
