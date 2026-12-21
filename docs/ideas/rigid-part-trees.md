# Rigid-part trees in the path tracer (NVIDIA forest demo port, step 4)

Research 20 Dec 2026, for docs/ideas/mega-geometry-forest.md item 5 (Paulo: "port all in order", 19-20 Dec).

## What the demo does

Source: nvpro-samples/vk_forest_ray_tracing 2c1831f8 (Apache 2.0).

- A plant is a set of elements, not a skinned mesh. SpeedTree leaf twigs are instanced elements, and branch meshes
  are elements in plant space, one per bone (forest_loader_speedtree_xml.cpp, around line 2060). Each element
  ("node") holds at most two bone weights (`MAX_BONES_PER_PLANT_NODE 2`, forest_shaderio.h).
- Every frame, forest_6_write_instances.comp.glsl `computeNodeBoneTransform3x4` builds a node's transform. It walks
  each weighted bone's parent chain and composes the stateless local sway (wind grid, time, per-bone amplitudes, from
  plant_sway.h). It then multiplies by the inverse bind pose and averages the two weighted matrices. That transform
  goes straight into the node's TLAS instance record (PTLAS, demo step 1). There is no skinning, no capture and no
  per-frame BLAS build. Every node's BLAS is static and shared by all plants of the species.
- Motion-aware LOD (plant_lod_bake.cpp `ommlod_createBoneMergeSchedule`, `motionErrorToDistance`):
  - A bone's motion arc is the corner distance times its maximum sway angle.
  - The bone with the smallest arc merges into its parent first.
  - A merged skeleton applies once its arc is under `lodAnimationErrorInPixels` (4.5 px at 1080p, 60 degrees).
  - Animation stops altogether under `lodAnimationSkipErrorInPixels` (2.5 px).
  - The merged skeleton's sway amplitudes are refitted to LOD 0's motion by non-negative least squares, area
    weighted (plant_lod_bone_fit.cpp), so every level follows the same wind.
- Limits the authors list: there is no per-vertex skinning, even close up. Joints between rigid branch elements can
  open slightly, and the demo accepts that.

## The fork today

- TreeGenerator.rigged trees carry about 48 bones. TreeWind3D solves every bone on the CPU: stateless, a damped
  cantilever per bone (trees.md 3a). It writes the poses into MultiMesh instance bones (trail bind poses in each
  record).
- Raster skins the mesh. Stems blend two consecutive segment bones over a fifth of a segment either side of each
  joint (`_skin_stem`), so a bending trunk stays one smooth tube.
- The path tracer captures each moving tree whole (`rt_vertex_frozen`, per-record split `_rt_bone_records`,
  PR 575/579): about 0.8 GB of capture per deer-wood beech. Rested trees trace their bind pose, rigid.
- The cost is the capture plus a BLAS build per moving tree per update. This is the largest remaining per-tree PT
  cost in a wooded view.

## Design

1. **Bone parts of a skinned surface** (MeshStorage, generic): an opt-in `RS.mesh_set_rt_bone_parts(mesh, enable)`.
   - At surface creation, every triangle goes to the bone of its vertices' largest summed weight.
   - The ray index buffer is reordered by bone, with a part table of (bone, first index, count).
   - One BLAS per (surface, part) over the bind-pose positions is built once and shared by every copy.
   - The hit reads the reordered indices, so shading needs no remap.
2. **Records, GPU-written:** a new job kind in multimesh_tlas_records.glsl, one thread per (copy, part).
   - The transform is node x record x the copy's pose of the part's bone. The pose is read from the record's
     instance bones, the same words the raster skinning reads.
   - The BLAS is the part's. PTLAS zones (step 1) take the rows: a 48-bone tree is about 100 rows over its surfaces.
3. **Which trees ride parts** (a screen rule, as Paulo asked for wind, 16 Dec):
   - A tree rides parts once the largest joint opening is under half a pixel. The opening bound is the stem radius
     at a joint x the largest angle between neighbouring bones in this wind (TreeWind3D knows both), plus the leaf
     flutter amplitude (`Rig.flutter`), which parts do not carry.
   - Nearer trees keep the capture, so close views lose nothing.
   - Past the wind's screen rule, trees rest whole, as now.
4. **Merge schedule (the demo's motion arcs),** only if part rows cost too much on the 4090: bones whose arc is under
   the error merge into their parent part. This is the demo's schedule on our bone tree, with no refit needed: the
   CPU solver poses the merged part by its parent's pose.

## Visual risk and checks

- Rigid parts open the outer side of a bent joint by r x dtheta. For a 0.3 m trunk at 0.01 rad that is 3 mm, which
  the half-pixel rule keeps under a pixel. Leaves are already rigid shoots per bone.
- Checks: trees bench `--stands` at 100% crops: captured vs parts frame-matched, raster vs PT. Memory: capture GB
  before vs after. 4090: BLAS build and trace buckets.

## Steps

1. MeshStorage bone parts + part BLASes (lavapipe: part BLASes trace the bind pose identical to the rested tree).
2. Record job kind + pose read; RecordSplit sends the trees inside the rule to parts instead of capture.
3. The half-pixel rule, from TreeWind3D's per-tree bound.
4. A/B on lavapipe, then the 4090 lines (pc-jobs next-batch-ptlas.md section 4).

## As built, steps 1-2 (20 Dec)

- `RS.mesh_set_rt_bone_parts(mesh, true)` (MeshStorage::group_rt_bone_parts): triangles go to their heaviest bone
  (summed over the three vertices; ties to the lower bone index, the parent side of a joint blend), counting sort by
  bone so each part keeps its triangles' order, reordered index buffer per surface plus (bone, first index, count).
  Existing surfaces are grouped from a one-time read-back of their skin and index buffers. TreeWind3D sets it on
  every rig it parses. Hazel (trees bench preset 5): 4, 38, 46 and 47 parts over its four surfaces (48 bones).
- `process_surface_bone_part()`: one BLAS per part over the surface's vertices and the part's index range (as the
  tet cage pieces), cached with the LOD levels (bit 63 keys).
- RecordSplit.bone_parts: plants that rest only for the capture budget (not off view, not under the 4 px motion rule)
  are entered as one TLAS row per part, at node x their record of that bone (a plant's bones' records sit in a row),
  with their own motion entries. CPU-written rows (they move every frame). No OMM on parts yet (alpha leaves take the
  any-hit path), no LOD.
- Needs `rendering/pathtracing/mesh_lod` (the per-record split only exists with it; default off until the 4090).
- A/B: `RT_BONE_PARTS=0` (rested whole, as before), `RT_BONE_PARTS=all` (every plant that would be captured is posed
  as parts instead: the cost and look of parts against the capture). Stats `BERLENGA_BONE_PARTS_STATS=N`.
- Lavapipe, trees bench `--wind --pt --presets=5 --frames=12 --speed=25 --cam=0,1.6,4.5 --look=0,1.4,0`
  (override.cfg mesh_lod=true): RT_BONE_PARTS=all against the capture, frame 5 and 11 mean abs 0.98 and 0.98 at a
  quarter resolution, the same as two captures' 4 spp noise (1.02); the swayed branches and their shadow match.
  The bench's `--still` mode poses nothing (`update(0.0)`): every bone at the root, so stills cannot test this.
- One lavapipe segfault in the first run (no split active there: mesh LOD off) did not repeat in six runs since,
  under gdb or not.
- Next: the half-pixel joint rule (step 3), so near plants past it stop being captured.

## As built, step 3: the half-pixel joint rule (20 Dec)

- TreeWind3D `_pose_joint_gap()`: per tree, over a stem's consecutive segment bones only (the joints raster blends,
  `_skin_stem`; a branch starts on its own bone, so where it leaves its parent raster parts as the bone parts do),
  the pivot's mismatch plus the wood radius times the turn between the two bones, plus the leaf flutter (parts trace
  the bind pose without the material's vertex motion). Published per stand as
  `RS.multimesh_set_rt_bone_part_error()` (on growth or a tenth's shrink); `_record_split_of()` poses a plant as parts
  instead of capturing it where that opening is under 0.5 px (`MeshStorage::bone_parts_take`, the motion test's model).
- Hazel (trees bench preset 5), lavapipe: 25 m/s gives 0.12 m (a segment turning 0.4 rad on its parent, attach 0.93
  moving its pivot 7 cm); 8 m/s gives 7.5 cm, 3.2 cm of it flutter. Counting the branch forks too gave 0.65 m (a twig
  at attach 0.07): wrong, since raster parts there the same way.
- Finding: for this shrub the opening never gets under half a pixel before the 4 px motion rule already rests the
  plant (the opening is about a quarter of the sway, the threshold an eighth). So the no-loss rule changes nothing
  here; big trees in light wind are where it can act. The demo accepts 4.5 px of animation error. Whether a looser
  joint tolerance is acceptable is a look call for the 4090 crops (section 4's C launch, every plant posed).
