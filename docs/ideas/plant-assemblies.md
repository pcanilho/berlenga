# Plants from instanced parts (assemblies)

Paulo picked "Start Nanite path in parallel now" (14 Dec 2026): the trees' instanced shoots (trees.md 9j) become an
engine feature. A plant is a base mesh (trunk and limbs) plus parts (shoots, leaves, culms, fronds) placed by
transforms inside it, drawn in raster and traced in the path tracer. Target: a deer wood tree variant from some
620 MB of mesh to tens of MB.

## Where we start (14 Dec, fork main e4da94d1)

- Near tree meshes record their leafy twigs and draw them from 18 prototype shoots: deer wood near meshes 3,246 MB to
  755 MB, glade oak variant 860 MB to 134 MB (trees.md 9j). Leaf area, crown shade and close-up colour within 2%.
- The parts ride on mesh metadata (`tree_shoots`) and VegetationField3D adds a MultiMeshInstance3D per tree and
  prototype (some 8,500 nodes in the beech stand's near cells). Nothing else (a plain MeshInstance3D, a bench, HLOD)
  draws them.
- Path tracer: `RenderingServer.multimesh_set_rt_merged` bakes a variant's shoot MultiMesh into one BLAS that every tree
  shares (one TLAS entry per tree and prototype). BLAS memory is that of the grown leaves, unchanged.
- Far meshes (1,445 MB in the deer wood) keep LOD 0 with relief bark and twin leaves for the path tracer: untouched.

## How others do it (latest first)

- **Unreal 5.7-5.9 Nanite Assemblies** (docs, UE 5.9; Witcher 4 demo, Unreal Fest Orlando 2025): an assembly is a
  base mesh plus up to 65k part instances (position, rotation, scale), one level only (no assemblies of assemblies).
  Part clusters go into the final mesh hierarchy at build time without duplicating part geometry; part transforms are
  applied during cluster culling; part root clusters merge into the lowest levels, so a far assembly is one cluster
  (an internal HLOD) and far parts lose their identity. Each assembly keeps its own copy of part data. Witcher 4's
  largest tree: 3.5 GB to 29 MB on disk, streaming memory for one view 36 MB to 2.7 MB; 500k instances of dozens of
  variants, 1-10 M polygons each. Example tree: 41 M triangles from 12 parts, 2,160 part instances, 850 bones. The
  docs say nothing about ray tracing; press (JPR, 20 Oct 2026) says Nanite traces simplified fallback proxies.
- **NVIDIA, Real-time Path Tracing of Massive Dynamic Foliage** (HPG 2026; JPR summary 20 Oct 2026): 60 M animated
  plants over 25 km2 path traced at 60 fps on an RTX 4090 (1440p to 4K DLSS, 1 spp, 2 bounces). Plants are skeletons
  of rigid part meshes; the first LOD steps merge bones and meshes (fewer instances, error bounded by expected sway in
  strong wind); fine leaves become opacity micromaps on proxy triangles where cheaper; past an animation cutoff plants
  are rigid instances; partitioned TLAS rebuilt per frame from a quadtree (partitions of up to 1,024 instances).
  Screen-space error 1 px for edge contraction, 4 px for OMMs and instance merging.
- **AMD, Ray Tracing Massive Amounts of Animated Geometry** (Gruen, HPG 2026): static BVHs inside deforming
  tetrahedral cages, 25k animated plants, about 47x less BVH memory. The fork has cages already (cage-lod.md).
- Two-level hardware RT (DXR, Vulkan) has no nested instancing: a part inside a plant inside a forest is either a
  TLAS entry per part per plant, or the plant's parts baked into one BLAS per variant. The paper and Unreal's own HWRT
  forest reports both keep instance counts bounded by merging parts by LOD and culling groups (instanced-forests.md).

## Plan

1. **Mesh parts in the RenderingServer** (done, b3182f65). `mesh_set_parts(mesh, multimeshes)` / `ArrayMesh.parts`:
   MultiMeshes whose records sit in the mesh's space. Every instance of that mesh draws them with its own transform,
   scenario, layers, visibility, shadows, visibility range and parent, LOD bias and instance shader parameters
   (RendererSceneCull keeps internal part instances), so a MeshInstance3D, a bench or HLOD draws an assembly with no
   extra nodes. Parts get the owner's frame as instance uniforms `assembly_origin`, `assembly_basis_x/y/z`. Path
   tracer: one TLAS entry per instance and part, each part's MultiMesh one merged BLAS shared by every instance
   (`multimesh_set_rt_merged`, e4da94d1). `ArrayMesh` saves its parts.
2. **TreeGenerator on it** (done): shoots as mesh parts. Clipped and grove shrubs too (tea, camellia, azalea,
   loropetalum, hawthorn, hazel, blackthorn): their clump-bent leaf normals (trees.md 5ad) ride in the record's
   INSTANCE_CUSTOM.rgb (the bend direction in the shoot's space), which the leaf shader leans the normal toward.
3. **Far LODs**: the far mesh's leaves as parts too (its LOD 0 twin leaves are most of the 1,445 MB), with parts
   merging into the base at coarse LODs (as Nanite's root clusters): measure, then build.
   Measured 14 Dec (deer wood, 2 variants a species): the glade beech far mesh is bark 116-120 MB (3.4 M triangles at
   LOD 0, the twigs) and leaves 147-155 MB; glade oak 83-117 and 62-91 MB. Far meshes are drawn as MultiMesh records
   (field cells), so their parts wait for step 4.
   The near mesh after shoots: glade beech bark 108 MB of ~120 (2.86 M vertices), of which the shoots' own twig tubes
   (one 3-sided tube a shoot, ~170 k shoots) are some 70%; leaves as parts 8 MB. Next lever: the twig tube in the
   prototype as a bark surface of the part (band-mean radius; the bark shader reads the tree's foot from
   assembly_origin as the leaf shader does; the tube's lichen, char and silt UV2 and LOD drop carried over).
4. **Parts through a MultiMesh** (a near cell's trees, a bamboo grove's culms: one MultiMesh of parent records).
   Agreed 14 Dec: built on PR 441 (GPU-driven plants) after it merges, its owner reviewing, no node-per-plant path.
   A MultiMesh whose mesh has parts draws each part once per parent record (transform parent x part, custom from the
   parent record): a second level in 441's MultiMesh cull-to-indirect pass writes the visible (parent, part) pairs
   per view (no static expansion: a near cell of trees would hold ~218 MB of records). Shaders read built-ins
   `ASSEMBLY_MATRIX` and `ASSEMBLY_CUSTOM` (parent frame and custom; for single-instance owners the same values as
   step 1's uniforms). Path tracer: one TLAS entry per (parent record, part) over the merged part BLAS, a PTLAS
   partition per cell, the entry's custom index pointing at the parent record. Replaces VegetationField3D's per-tree
   part nodes.
   Built 14 Dec (branch claude/plant-parts-multimesh-179728711910104, off PR 441): a MultiMesh instance whose mesh
   has parts gets internal part instances (base the owner MultiMesh, `set_assembly_part` the part MultiMesh). A part
   draws owner records x part records instances; set 2 binding 2 holds the part records, the push constant word
   `assembly` their count, stride, colour/custom flags (bits 0-28; 29 single owner; 30-31 thinning). The GPU cull
   tests the owner record against the part MultiMesh's box and multiplies its counts. There is no per-part cull yet
   (the planned second level): a kept record draws all its kept part records; parts sit close to their record, so
   per-part culling waits until a measurement shows it pays. Path tracer: the merged part
   BLAS once per owner record (rest mesh, no wind capture yet; `ASSEMBLY_CUSTOM` is zero there). The field's per-tree
   part nodes are gone. Stage bumps plant_sets_v8, plant_variants_v5.
   **Scale finding**: the near glade beech is 18 parts and 163,343 part records. Drawing every shoot of every far
   tree (thousands in view) cannot scale, so far trees thin (step 6) and later go to voxels (step 7).
6. **Thinning bands** (Paulo's pick 14 Dec 23:05Z, "thinning bands now, voxels next"): stochastic simplification
   (Cook, Halstead, Planck and Ryu 2007) by record. `mesh_set_parts_thinning(mesh, keep_per_level)` /
   `ArrayMesh.parts_thinning` (0.75, 0.5 or 0.375 per level): from LOD 1 each owner record draws only the first
   `assembly_thin_parts(P, level)` records of each part (integer, the same in the cull fill and the vertex shader),
   grown by sqrt(P / kept) about the part's origin so the area stays. The level is the part mesh's own LOD band (one
   draw per band already, step 3b of gpu-driven-plants.md), so the push constant carries the band's first record
   slot and kept count. A part mesh's levels under `ArrayMesh.part_thinning_error` change its shape only and thin nothing
   (gorse's spines and pods, trees.md 5u). TreeGenerator: far meshes (near split off) build their shoots as parts too, each prototype's
   origin at its leaves' centre, records shuffled (a prefix is a fair sample), every surface of a prototype given the
   whole TREE_LODS ladder (all leaves: the records thin instead, 0.5 a level, as TREE_LODS' leaf keep 0.5, 0.27, 0.15,
   0.08, 0.04 does a grown far mesh), the twig tube dropped at its first level thicker than it. Field numbers (albedo,
   crown base, triangles) and the crown hull read a far mesh's parts laid out flat from each part's first 4096 records
   (`PlantGenerator.flatten_parts_sampled`); `ArrayMesh.get_aabb()` includes the parts. Stage bumps plant_sets_v9,
   plant_variants_v6. The path tracer traces every shoot (the merged BLAS).
   Bounds (PR 537 review): a kept record grows past the un-thinned box, so the part box is grown by (s - 1) x the
   records' reach (the farthest a record's mesh reaches from its origin, `MultiMesh.reach` in RD storage), with s the
   scale at the job's deepest band (GPU cull) or the part mesh's deepest level (the owner mesh's AABB). A part draw's
   band starts at band x count x views, as the cull fill writes multi-view jobs.
7. **Far trees: clustered LOD + opacity micromaps** (Paulo's pick 15 Dec 10:24Z, replacing "voxels next"). The research
   that led to it, kept below, first read the voxel option: Nanite Voxels in UE 5.9 (experimental docs, read 14 Dec): clusters of at most 128 4x4x4
   bricks, chosen per cluster where their error is below the triangles', per-voxel normal distributions sampled
   stochastically, no billboards; the docs say nothing on ray tracing. Repo start point: vegetation_voxel_lod.cpp.
   Research 15 Dec (latest first):
   - van Antwerpen, Gautron, Biddulph, Kubisch, Schmid, Stich (NVIDIA), "Real-time Path Tracing of Massive Dynamic
     Foliage", PACMCGIT 2026 (doi 10.1145/3820021): partitioned TLAS + automatic clustered LOD + opacity micromaps
     that replace irreducible detail (twigs, needles, leaf clusters) with opacity masks, LOD and animation error
     bounded in screen space, tens of millions of plants. Per the Jon Peddie write-up: 5 x 5 km, 60 M plants, RTX 4090,
     60 fps at 1440p (DLSS to 4K), 1 spp, 2 bounces; 1 px error for edge collapse, 4 px for OMMs and instance merging;
     the last level is three OMM planes per plant; rigid instances past an animation cutoff; small far plants stamped
     into the terrain, large ones merged into one aggregate mesh per group; TLAS partitions of up to 1,024 instances.
   - UE 5.7/5.9 Nanite Foliage voxels: raster only. Ray-traced shadows of voxelised Nanite Foliage come from the
     fallback mesh (Epic forum, 31 Jan 2026: "the assemblies are too compute intensive to ray traverse"); VSM is the
     suggested shadow path. No Epic number on voxel ray tracing.
   - Gruen (AMD), "Ray Tracing Massive Amounts of Animated Geometry", HPG 2026: tetrahedral cages, rays moved into the
     static mesh's frame; 25,000 wind-animated plants, 80 GB / 300 ms of BVH work down to 1.7 GB / 3.3 ms (RX 9070 XT).
     The fork already has tet cages (fork-cage-lod).
   - Fabre et al. 2026 (arXiv 2604.13191): SGGX-per-voxel microgeometry LOD (6 bytes a lobe, 8^3 blocks), CPU volume
     path tracer, fabrics and fibres; no hardware ray tracing.
   - Wang et al. (NVIDIA), "Real-Time LOD Rendering with ReSTIR", SIGGRAPH 2026: reservoir reuse across LOD changes
     through a shared UV space; needs consistent UVs across a plant's levels.
   Reading: no shipped or published system path-traces voxel foliage on hardware RT; the one that path-traces forests
   at this scale uses clustered triangle LOD, OMMs and aggregates. A voxel far LOD here would need its own traced form
   (procedural AABB hit groups over bricks, or a triangle/OMM stand-in), or the path tracer and raster would disagree,
   as UE's shadows do.
   Plan, from the NVIDIA paper's model mapped onto what the fork has (15 Dec, fork main 8f57f5cc):
   - Where the path tracer is now. A rested part under records is one merged BLAS of all P part records at the
     instance's level (the level of the MultiMesh's nearest point), entered once per owner record. Far trees trace
     every shoot at near-tree detail, which raster thins (step 6). A captured (wind) part is one capture of every
     owner record's thinned parts at that one level. The merged MultiMesh BLASes carry no opacity micromap
     (opacity-micromaps.md left merged MultiMeshes as a follow-up), so every leaf hit runs the any-hit.
   - 7a. **Per-record levels in the path tracer** (the paper's clustered LOD at the granularity the fork already
     has, raster's thinning bands). Each owner record takes the level raster's cull gives it (multimesh_cull.glsl:
     the gap to the record's box times the LOD multiplier, against the part mesh's switch lengths scaled by the
     record), never finer than the instance's. A level's merged BLAS holds the first parts_thinned(P, step, level)
     part records at that mesh LOD, each grown by sqrt(P / kept) about its origin as the vertex shader grows it; it is
     shared by every owner record and every instance at that level (one entry per part MultiMesh, surface and level).
     Hits take the growth back when they put the part record's transform back (FLAG_INSTANCE_XFORM), so vertex()
     sees what raster's MODEL_MATRIX gives. The path tracer then traces what raster draws, at the paper's 1 px rule
     (Godot's screen-space edge test).
   - 7b. **Micromaps on merged MultiMesh BLASes**: a copy's triangles are the source's in order, so the merged
     BLAS's micromap index buffer is the surface micromap's replicated per copy (as the replicated index buffer is),
     per mesh LOD (a micromap is baked per LOD index buffer). Two-state on indirect rays (Indiana Jones, Valence).
   - 7c. **Rigid past an animation cutoff**: the capture holds only the owner records near enough for wind to show
     (the paper bounds animation error in screen space); farther records take 7a's rested levels.
     Built (16 Dec). What is captured today: tree parts are not (TreeGenerator's leaf shaders are `rt_vertex_static`);
     the captured parts under records are PlantGenerator's (bamboo twigs, `rt_vertex_far_rest`). Rigged trees
     (TreeWind3D, leaves as geometry, `rt_vertex_frozen`) do sway in the path tracer within the wind range: their
     MultiMesh was captured whole, every tree or none (corrected 16 Dec; split by tree in 7e). Before, such a part was captured or rested as one block per MultiMesh: a stand straddling
     the capture budget's distance kept every plant's capture, and the planes (7d) stayed out of any captured group.
     Sources: the paper is unreadable here (ACM fetch fails); summaries give an animation cutoff past which plants
     become rigid instances, and 1 px edge contraction / 4 px OMM and instance merging tolerances (Jon Peddie,
     "AMD, Nvidia rework foliage rendering"). Unreal's ray tracing stops evaluating world position offset past a radius
     (r.RayTracing.Geometry.StaticMeshes.WPO.CullingRadius, 120 m default; instanced meshes not at all by default, as
     each instance would need its own BLAS; Ray Tracing Performance Guide, UE 5.9). Built per owner record:
     - `RenderRaytracing::RecordSplit`, once a frame with the capture budget (`_update_capture_budget()`), per owner
       MultiMesh, under `rendering/pathtracing/mesh_lod`, for parts whose shader may rest: a record rests when out of
       view past `vertex_capture_rest_distance` and its shadow cannot fall in view either (Paulo, 16 Dec: off-screen
       trees still cast moving shadows; `_rest_view_sees()` sweeps the box along each shadowing directional light to
       a box height below its base, and whole instances take the same test under mesh_lod), past the budget's distance (records
       are the budget's candidates one by one, nearest first), or, with a declared `vertex_motion_bound`, once the
       bound is under 4 x the LOD threshold on screen (`MeshStorage::motion_rests()`, the planes' 4 px): Paulo's rule
       (16 Dec), the falloff is the sway's size on screen, so trees and tall plants keep it farther than herbs.
       Bamboo and other VegetationField3D plants declare no bound yet (asked of the vegetation thread, from their
       measured wind law), so in view they keep their sway at any distance until the budget.
     - The capture draws the kept records only: `RTCaptureDraw::record_list` points at their list
       (`rt_capture_record_lists`, set binding 2) and the vertex stage reads record slot r as the r-th listed record. A
       different set of records is another capture (`Stamps::records`: rebuilt, not refit); since 7e the last capture
       and the set it holds (`RTCaptureState::records`) are traced until the new one is recorded.
     - Hits read the owner record (ASSEMBLY_CUSTOM) through `RTAssemblyRecords::owner_list_address` (48 bytes now), the
       list stored in whole entries of the same buffer.
     - The resting records go through `_push_part_levels()` as an uncaptured part does: per-record levels (7a) and the
       far planes (7d), which now keep a captured group's resting records instead of leaving the whole group.
     - Lavapipe, 16 moso bamboo (one MultiMesh, 24 twig parts each) from 8 m to 520 m ahead and 4 behind the camera
       (20-90 m), wind 6 m/s, `RT_RECORD_SPLIT=0` is the before: capture estimate 246 -> 190 MB and traced
       primitives 3.01 M -> 2.50 M (the 4 behind rest; 12 keep their capture), frames alike but for a frame of wind.
       With the shadow test, 13 keep it (2.58 M): the nearest plant behind casts its shadow into the view.
       Under a 60 MB budget the block could not fit, so before every plant rested, the one at 8 m included; now
       the budget's distance lands at 14.9 m and that plant keeps its capture.
   - 7e. **Rigged trees split by tree** (16 Dec, Paulo: the sway rule is on screen, with a falloff, and trees and
     anything bigger keep it farther; "otherwise we get a very different scene"). TreeWind3D trees are one
     MultiMesh whose records are bones (47-48 a tree, read in a row by each drawn instance), captured whole up to the
     wind range: a 13.5 M vertex beech is about 0.8 GB of capture a tree. Sources, newest first: Unreal 5.9 Nanite
     Foliage stops animating trees under a screen size (Animation Min Screen Size, default 0.1) and renders them in
     their bind pose, and notes virtual shadow maps need animation off in the distance; Epic (forum, July 2026)
     says instanced skinned meshes are not ray traced and per-tree world position offset BLASes are costly, so limit
     simulated instances (Dynamic Wind caps active instances, 256 by default); NVIDIA's massive dynamic foliage
     (HPG 2026, summaries) turns plants past an animation cutoff into single rigid instances, close hero trees still
     skinned. Built:
     - The split counts trees, not bone records (`_rt_bone_records()`: a MultiMesh of instance bones whose drawn
       instances carry no per-copy COLOR/CUSTOM the hit would read by copy). A tree's root bone places its box.
       Records rest by 7c's tests: out of view past the rest distance with its shadow out of view, past the budget's
       distance, or TreeWind3D's published `vertex_motion_bound` (its largest sway) under 4 px on screen.
     - The capture draws the kept trees only (the record list remap now applies to any captured MultiMesh, not only
       to parts). The resting trees trace rigid in their bind pose: one expanded entry over the surface's own BLAS,
       one TLAS instance each, placed by its root bone (`PendingMMSurface::rested_records`; never merged).
     - Fixed with it, in the budget: copies were counted as MultiMesh records, so a 47-bone tree weighed 47 trees
       and a stand alone filled the budget, resting every grass blade and bamboo in view (reserved "never rest"
       ran to hundreds of GB). Copies are drawn instances now.
     - Budget hysteresis: the distance shrinks at once to where the captures fit and grows back only with a tenth of
       the room to spare. Resting a capture lowers the measured bytes per estimated byte (each entry's fixed
       overhead), which let it back in: 8 hazels flipped their sixth tree every 11 frames.
     - A change of set no longer drops the surface: a records-only rebuild keeps the entry's last capture bound
       (`CaptureBinding::keeps_capture`) and gather reads the set it holds, its complement resting, until the
       scheduler records the new set. Before, every change of set left the surface out for 1-2 frames (grass and
       bamboo under 7c too). Far planes follow the held set.
     - Lavapipe, 8 hazels (1.5 M vertices, 6.6 m) at 6-140 m ahead and 2 behind, 1 GB budget: before, all 8
       captured, measured 1418 MB over the budget; now 5 kept (45 m), 970 MB, settled with no flips, frames alike.
       Forced alternation of the kept set every 11 frames: no dropped frame. A beech stand does not get ready on
       lavapipe (0.8 GB a tree); the 4090 run measures it.
   - 7d. **Last level, three opacity-micromap planes per plant**: past the coarsest thinned level, a tree becomes
     three perpendicular quads through its crown with a two-state micromap of its coverage and baked shading per
     micro-triangle (the paper's final level, used only when cheaper than the triangles at 4 px of error). Raster
     keeps HLOD impostors there; the planes are the traced form of the same far tree.
     Paulo's pick (15 Dec 20:18Z, card): the planes, as the paper has them. Built (15 Dec):
     - Engine: `RenderingServer.mesh_set_parts_ray_planes(mesh, planes_multimesh, error)` / `ArrayMesh.ray_planes`
       + `ray_planes_error`. The scene cull adds the planes as one more part under records, ray-only (raster's
       `_fill_render_list` skips it). Per owner record, `MeshStorage::ray_planes_take()` tests the planes' error,
       scaled by the record, against the gap to the whole plant's box at 4 x the LOD threshold (the paper's 4 px):
       the planes part enters that record and every other part leaves it out, so exactly one form traces it. Planes
       stay out for an assembly whose parts are captured (wind; a capture holds every owner record) and without
       `rendering/pathtracing/mesh_lod`.
     - Bake: `PlantGenerator.add_ray_planes(mesh, size)`: the parts alone (not the trunk), flattened, rastered
       orthographically onto planes X, Y, Z through their box centre, 4 x 4 samples a texel. Alpha is the coverage
       dithered to two states (4 x 4 Bayer), so the runtime opacity micromap bake makes a two-state micromap whose
       mean opacity is the parts'; albedo, back light and tangent-space normal of the nearest leaf on each side (two
       atlas rows, the shader picks by FRONT_FACING). Error = the parts' area-weighted mean distance to their nearest
       plane (a geometric error, as the LOD edge lengths are). Shader keeps the leaf shader's per-tree crown tone
       (ASSEMBLY_MATRIX hash). Not baked: fire/wear state.
     - Crown energy (16 Dec, after the first planes came out about a quarter brighter than the shoots on lavapipe,
       sun and sky alike). Two causes. (1) The bake read the leaf shader's `crown_tint_variation` as 0, since
       `get_shader_parameter()` is nil for a uniform left at its default: every far tree took the untinted tone
       (HLOD impostors too). Uniforms now fall back to the shader's default; planes' albedo matches the shoots within
       1%. (2) The shoots shade each other through the whole crown; three planes only where a ray crosses another
       plane. As prefiltered occlusion (Lacewell, Burley, Boulos and Shirley 2008), each texel's face scales by the
       ratio of its leaves' visibility among the shoots (13 sky directions, exact, from 1024 x 1024 depth maps of
       the parts along each; 512 lit 3-10% more leaves) to the planes' own visibility at the texel (the other two
       planes' coverage), per side: reflection by the lights on the face's side, back light by those beyond.
       That ratio alone came out about 15% too dark under the sky: what the shoots intercept they partly scatter on
       (the path tracer's bounces), so it is taken to the power sqrt(1 - sigma), sigma the leaves' reflectance plus
       transmittance per channel (Goudriaan 1977's extinction for scattering leaves). Lavapipe, 7 deer-wood beech
       at 250 m, crown mean sRGB, planes vs shoots: 110/140/90 vs 110/142/84 (shoots launch to launch 1-2 levels);
       before: 134/155/113 vs 112/141/90. Sun-only checks on lavapipe were unusable (linear output with no sky came
       out red), so the 4090 A/B judges the sun-lit side.
     - TreeGenerator: far meshes with instanced shoots call it (`ray_planes`, on); stages plant_sets_v15 /
       plant_variants_v12 (v13/v10 before the fork-bend rigs merged).
   - 7f. **Far aggregates** (20 Dec, NVIDIA forest demo port step 2, docs/ideas/mega-geometry-forest.md item 9).
     Source: vk_forest_ray_tracing 2c1831f8, `shaders/forest/forest_2_update_groups.comp.glsl` and
     `plant_lod_omm_proxy.cpp` `createGroupOmmGeometry()`. The demo bins plants into groups (128 m cells x size
     layers); each group with a medium or large plant bakes one geometry that concatenates every plant's coarsest
     form (three OMM triangles off its box), micromaps shared through the per-plant OMM indices. A group switches as
     a whole, per frame, from individual plants to that one BLAS once the distance to the group's box passes the
     largest of its plants' last-level end distances (`startDistance`, jittered), so membership never changes and the
     geometry is baked once. The fork's equivalent of the demo's last level is 7d's planes: one TLAS row per tree.
     Port: per owner MultiMesh and planes part, the owner records are binned by 128 m cell of their origin in node
     space (fixed membership, rebuilt when the records change). A cell's group takes its aggregate when the planes'
     test passes on the group's box with the group's largest record scale (the box is nearer than any of its plants,
     so every plant would take its planes too) and none of its records is captured. The aggregate is a MultiMesh the
     renderer keeps for the group, records = owner record x part record, merged into one BLAS by the regular merge
     path (`multimesh_set_rt_merged` rules, OMM index replicated as 7b), entered once. The hit finds each copy's owner
     record through the RTAssemblyRecords owner list (as 7c's captured splits do), so instance colour and custom data
     stay per tree. Cost: the planes' triangles once per tree in the group BLAS (tens of triangles a tree); saves a
     TLAS row and a BLAS entry per far tree, and the TLAS over far stands holds one box per cell instead of one per
     tree (the trace side of the demo's win).
     Hit fix found by the first A/B (lavapipe stands, 128 m cells): with the owner record baked into the copy rather
     than the TLAS row, `ASSEMBLY_MATRIX` was the node's matrix, so every tree of a group took one crown tone (band
     ~3% brighter). The hit now rebuilds each copy's transform as owner record x part record whenever the copies
     hold both (RTAssemblyRecords.parts != 0: far aggregates and 7c captures), for `ASSEMBLY_MATRIX` and for
     vertex()'s own space (`assembly_owner_transform()`), and such entries carry both record addresses even without
     colour or custom data. 7c captures (bamboo twigs) had the same gap: their copies carry no record data, so
     vertex() ran in the node's space with the node as `ASSEMBLY_MATRIX`; it now runs in the part record's space under
     its own plant, as raster does.
   Each step: raster and path traced 100% crop against the grown plant, BLAS memory and TLAS counts on the deer wood
   stand, plant suites.
8. **Grass and bamboo** (vegetation thread): bamboo twigs as parts on main 2dacd512 (off until step 4).

## Shared steps (modules/vegetation/plant_parts.h)

Every generator building a plant from parts uses `PlantParts`:
- `quantile_edges(values, bands)` / `band_of(value, edges)`: bands of equal counts (a tree's shoot elevation).
- `nest_bands(outer, outer_count, inner, inner_bands)`: each site's prototype, its outer band (elevation x leaf count
  class for trees; elevation x roll for bamboo) then equal-count bands of an inner value (length) within it.
- `best_of(attempts, good, grow, keep)`: a prototype is the best of up to N growths against the band's laws (trees:
  leaf area, inclination and tint; bamboo: leaf area), so one draw doesn't set the band's totals.
- `kept(site, seed, salt, keep)`: stable thinning, so a band keeps its leaf area when its prototype carries more.
- `make_part(mesh, records, custom, r_buffer)`: the part's MultiMesh, written as one buffer (a headless server keeps
  it; per-record setters are dropped there), traced merged.

Every step: 100% crop raster and path traced against the grown plant, memory on the deer wood stand, tree tests.
