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
