# Instanced parts for grass and bamboo: plan (14 Dec)

The trees' pattern (trees.md, "instanced shoots", main e4da94d1): a plant's repeated sub-parts grown once as a few
prototypes, placed per plant by a MultiMesh of records, traced as one merged BLAS per variant
(`RenderingServer.multimesh_set_rt_merged`), per-plant hashes from an instance uniform (`shoot_tree_root`). The same
idea ships as Nanite Assemblies in Unreal 5.7's Nanite Foliage (Nov 2025: a foliage mesh built from instanced parts,
with voxels far away and skeletal wind), the newest engine source for it.

## Where the geometry is (cloud, 14 Dec, main 845e28b4)
| Plant | Vertices a variant | Repeated part |
|---|---|---|
| Bamboo near variant (make_bamboo) | 461k-486k | leaves 94% (434k-459k), branchlet fans of a few leaves |
| Woody shrubs (tea, camellia, azalea, loropetalum) | 122k-380k | leaves 40-85% (TreeGenerator: the trees thread's shoots) |
| Herbs and grasses (PlantGenerator presets) | 0.7k-38k | none worth it (a whole plant is a few thousand vertices) |
| Grass (GrassField3D) | one blade mesh | already a prototype plus a MultiMesh of records per tile |

## Plan
1. Bamboo leaves (vegetation): record each leafy branchlet (base, heading, elevation, length, leaf count) instead of
   growing it, band them as the trees do (elevation x leaf count x length), grow one prototype a band with the same leaf
   rules, place by a per-variant MultiMesh, mark it rt_merged, per-culm hashes from an instance uniform. Gate: leaf area
   and crown occlusion within 1% of grown, raster and PT stills at 100% crop. Gain: a variant's leaves about 10x
   smaller, so groves can carry many more variants (no visible repetition) for the memory 4 take now; trace cost is
   unchanged (same triangles in the merged BLAS).
2. Grass tiles (vegetation): tiles are cut smaller only to stay under `multimesh_merged_blas_max_triangles`
   (`_fit_tile_size`); rt_merged would keep full tiles (fewer TLAS entries and nodes). Measure first on lavapipe: RT
   vertex capture and BLAS size per tile for wind-bent blades, then decide.
3. Woody shrubs: owned by the trees thread (shoot instancing is off for clipped shrubs today).
4. Shared code: the banding and prototype growth should be one helper both generators call, not a copy; agreed with
   the trees thread through the coordinator. The Nanite-class path Paulo started in parallel decides the far side.
