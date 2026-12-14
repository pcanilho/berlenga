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

1. **Mesh parts in the RenderingServer.** `mesh_set_parts(mesh, parts)`: [part mesh, MultiMesh] pairs in mesh space.
   Every instance of that mesh draws its parts with its own transform, layers, shadows, visibility range and
   instance uniforms (RendererSceneCull keeps internal part instances), so a MeshInstance3D, a bench or HLOD draws an
   assembly with no extra nodes. Path tracer: one TLAS entry per instance and part, each part's MultiMesh one merged
   BLAS shared by every instance (step done in e4da94d1). `ArrayMesh` saves parts with the mesh.
2. **TreeGenerator and VegetationField3D on it**: shoots as mesh parts, the field's per-tree nodes gone.
3. **Far LODs**: the far mesh's leaves as parts too (its LOD 0 twin leaves are most of the 1,445 MB), with parts
   merging into the base at coarse LODs (as Nanite's root clusters): measure, then build.
4. **Parts through a MultiMesh** (a near cell's trees in one MultiMesh): per tree draws now; GPU expansion of tree x
   part records with culling belongs with the GPU-driven plants work (PR 441, gpu-driven-plants).
5. **Grass and bamboo** (vegetation thread, via the coordinator): culms, blades and leaves as parts the same way.

Every step: 100% crop raster and path traced against the grown plant, memory on the deer wood stand, tree tests.
