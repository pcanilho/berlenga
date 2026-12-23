# Opacity micromaps on animated foliage and cluster BLASes

[opacity-micromaps.md](opacity-micromaps.md) bakes a micromap per (mesh surface, alpha texture, UV transform) for
static surfaces traced with the plain hit group 0 alpha test. The foliage that costs the path tracer most is left out
twice: tree leaves are custom shaders (BaseMaterial3D code with the fire blocks added, tree_generator.cpp), and wind
makes them captured surfaces, which since 4 Dec trace cluster BLASes ([mega-geometry.md](mega-geometry.md)). This note
brings micromaps to both.

## Sources (newest first)

- The Witcher 4 foliage (GDC 2026, NVIDIA; Wccftech 10 Mar 2026): RTX Mega Geometry clusters, partitioned TLAS and
  opacity micromaps together for path-traced forests of tens of millions of plants.
- van Antwerpen, Gautron, Biddulph, Kubisch, Schmid, Stich, "Real-time Path Tracing of Massive Dynamic Foliage"
  (HPG 2026, DOI 10.1145/3820021): partitioned TLAS + automatic clustered LOD + opacity micromaps; unique animation
  per plant; detail that cannot be reduced further (twigs, needles, leaf clusters) becomes compact opacity masks.
- `VK_NV_cluster_acceleration_structure`
  ([VkClusterAccelerationStructureBuildTriangleClusterInfoNV](https://docs.vulkan.org/refpages/latest/refpages/source/VkClusterAccelerationStructureBuildTriangleClusterInfoNV.html),
  [proposal](https://docs.vulkan.org/features/latest/features/proposals/VK_NV_cluster_acceleration_structure.html)):
  a cluster or cluster template takes `opacityMicromapArray` (0 disables micromaps for it) and
  `opacityMicromapIndexBuffer` (one index per cluster triangle, 0 means the triangle's index in the cluster); the
  build needs `VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_CLUSTER_OPACITY_MICROMAPS_BIT_NV` in the operation's input flags.
  A template keeps its non-positional properties, which its instantiations inherit: the instantiate record has no
  micromap fields.
- Indiana Jones and the Great Circle (NVIDIA blog, 2025): four-state micromaps cooked offline for static models with
  covermaps; shadow rays use four states, indirect rays force two (`gl_RayFlagsForceOpacityMicromap2StateEXT`).
  RTX 5080, Peru: TraceMain 7.90 to 3.58 ms, any-hit samples 17% to 3%. The post does not say micromaps went on its
  animated vegetation BLASes. A micromap indexes triangles and reads UVs, never positions, which is why moving
  vertices can keep it (VK_EXT_opacity_micromap: the per-triangle index and the micro-triangle states only).

## What the fork does

1. **BaseMaterial-derived custom shaders opt in.** `render_mode rt_opacity_albedo` promises that the cut-out is
   BaseMaterial3D's: `texture_albedo.a * albedo.a` at `UV * uv1_scale.xy + uv1_offset.xy` against the material's
   `alpha_scissor_threshold` (what the shader writes to `ALPHA_SCISSOR_THRESHOLD`), and that anything else only cuts
   more. The bake reads those uniforms and that threshold. Transparent micro-triangles are then exact. Opaque ones are
   exact only when the camera cut-out is the shader's only discard (`discard_only_camera_cutout`; the tracer compiles
   the cut-out away and handles it with its probe rays). Otherwise (fire, distance fade) they bake as unknown-opaque
   and whole-opaque triangles take `FULLY_UNKNOWN_OPAQUE`, so the any-hit still runs there and only the holes are
   skipped. The micromap key carries that choice.
2. **Animated surfaces keep their micromap.** A micromap reads UVs, never positions, and wind moves positions only. A
   captured surface traced at LOD 0 (other levels have other triangles) keeps the mesh's triangle order, so its
   classic BLAS build attaches the surface's micromap. BaseMaterial code writes UV in vertex() (the UV1 transform),
   which the promise above covers. RD frees a BLAS with its micromap, so the micromap stays while a persistent TLAS
   slot traces one of those BLASes, and a captured entry whose BLAS went with it builds a new one.
3. **Cluster templates carry it.** Templates are cut from LOD 0 indices in mesh order, so cluster c's triangles are mesh
   triangles first..first+n, and its micromap index buffer is the surface's at first x 4 bytes. A surface with a
   micromap gets its own template set, keyed by the index buffer and the micromap's serial, built with the allow flag
   (set on template and instantiate operations alike whenever micromaps are on). Instantiations inherit it. The plain
   templates trace the surface until its set is built. Template builds read the micromap by device address, which
   RD's graph does not track, so they take only micromaps built in an earlier frame. A micromap outlives the
   templates that reference it; when its surface changes, its templates stop being handed out and are freed once no
   copy uses them.

The tree generator's leaf shaders need `render_mode rt_opacity_albedo` (trees and vegetation owners).

Not in scope here: far-LOD opacity-mask proxies (the paper's replacement of twigs by masks) belong with the trees
thread's far band; merged MultiMesh BLASes stay as opacity-micromaps.md lists them.

## Validation

Lavapipe has neither extension: the cloud checks the build and that nothing changes without them. On the 4090: the
willow and bamboo shots with `rendering/pathtracing/opacity_micromaps` on and off (any-hit invocations and trace time
from the PT timing split), and the 100% crop parity gate.

## Hierarchy levels and streamed pages (16 Dec plan)

Gap: a surface with a micromap never takes the cluster LOD hierarchy (`RTClusters::use()` keeps `p_cluster_lod` off
when `omm` is set, since level triangles are not the mesh's), so alpha-tested foliage traces whole LOD 0 templates and
none of the streaming path (5b pages, level BLAS pool, hit streaming). The HPG 2026 foliage paper and The Witcher 4
(GDC 2026) put clustered LOD and micromaps together; Paulo, 15 Dec: far trees = clustered LOD + OMM.

Plan (off with `rendering/pathtracing/opacity_micromaps` off, and only where cluster LOD already runs):
1. **A second micromap per surface over the hierarchy's triangles.** The cluster DAG's index buffer holds every level's
   clusters one after another (full detail first), and the levels read the mesh's own UVs, so the same setup and bake
   passes run with the DAG index buffer in place of LOD 0's (`RTOmmKey::hierarchy`): one micromap entry per DAG
   triangle, deduplicated as today. Coarse levels' triangles are larger, so their subdivision level comes out higher
   from the same UV-area rule; the per-surface byte cap already drops levels when it would overflow.
2. **DAG templates carry it** as LOD 0 templates do: cluster k's micromap index address = the hierarchy index buffer +
   first_triangle x 4 (DAG clusters are consecutive triangle ranges). Keyed by the micromap serial, built only from a
   micromap built an earlier frame; until then the hierarchy traces without it (any-hit decides, same image).
3. **Static and page-built levels** (5b/5c): instantiated levels inherit from the templates; page-built CLAS
   (`CLUSTER_OPERATION_BUILD_TRIANGLES`) need micromap fields in `RD::ClusterTriangleRecord` (Vulkan encode and the 5d
   record layout: the array address per surface, the index address per cluster from its first triangle) and the
   operation's allow flag.
4. Checks: cloud = build, shader variants, the 5d self-test with micromap fields (lavapipe has neither extension). 4090:
   willow/bamboo PT with cluster LOD on, micromaps on vs off (any-hit count, trace time, 100% crops).

### As built (16 Dec, PR 546)
- `RTOmmKey::hierarchy`: `_omm_setup` reads the cluster DAG's index buffer (16 or 32 bit) in place of LOD 0's; the
  rest of the bake is shared. Requested only for surfaces with a hierarchy while `pathtracing/cluster_lod` is on.
- Captured copies: `RTClusters::use(..., p_omm_hierarchy)` lets a micromapped surface take the hierarchy once that
  micromap was built in an earlier frame; until then it keeps LOD 0 templates with the LOD 0 micromap (as before).
- Cached static levels: `use_static_level(..., p_omm)` builds levels from a DAG template keyed by the micromap's
  serial (a separate `StaticSurface`); instantiations inherit it. `forget_micromap()` frees those surfaces with it.
  The static INSTANTIATE operation now sets `allow_opacity_micromaps` like the template builds (they must match).
- Page-built CLAS: `RD::ClusterTriangleRecord` and the 5d record layout carry the micromap and index addresses (the
  prototype always says 32-bit indices 4 bytes apart; a 0 address means none); page record jobs grew to 64 bytes with
  the surface's micromap and index base; host and GPU records both set them. Self-test covers a micromapped job.
- 4090 line: next-batch-mega-geometry.md "16 Dec: opacity micromaps on cluster LOD levels".
