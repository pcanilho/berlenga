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

## Bamboo parts built (14 Dec, off by default)
`PlantGenerator.bamboo_parts`: each twig is grown as before (same draws, so culm and branches are as grown), its leaf
area measured and its geometry taken back out. Twigs are banded (PlantParts::nest_bands) by elevation (3, equal counts) x side roll (2, folded
over a half turn) x length (4, equal counts); a band's prototype is the best of up to 32 growths by leaf area (over
preferred, then thinned by hash to the band's mean). Stems are drawn per twig from the prototype's stem, so leaves sit
on them. The mesh carries its parts as `ArrayMesh.parts` (main b3182f65; MultiMeshes, records in plant space, rt_merged,
written as one buffer by the shared `PlantParts` helpers, main a7e8e4be, so a headless server keeps them); its custom AABB
holds the parts; field stats and the far impostor (`flatten_parts`) count the parts' leaves.

Part mode in the plant shader (`#define PLANT_PARTS`, a variant made only when used): the plant frame and custom come
from `assembly_origin`, `assembly_basis_x/_y/_z`, `assembly_custom`; the vertex is shaped in plant space and put back.
These become the `ASSEMBLY_MATRIX` / `ASSEMBLY_CUSTOM` built-ins when `mesh_set_parts` lands (trees thread, on PR 441:
parts drawn once per parent MultiMesh record, one TLAS entry per record and part over a shared merged part BLAS).

Cloud gate, 4 culms (seeds 9900-9903), grown vs parts:
| | grown | parts |
|---|---|---|
| leaf area | 1 | 0.995 to 1.004 |
| leaf radius from the culm p50 / p90 / p99 | | within 1% |
| leaf height p10 / p50 / p90 | | within 0.02 m |
| mean leaf \|n.y\| | 0.712 / 0.727 | 0.705 / 0.721 |
| vertices a culm | 376k-650k | 21k-38k + 10k-11k shared by the variant's 24 prototypes |
| generate() | 0.6-1.1 s | 0.13-0.19 s |

Lavapipe raster, one culm (parts nodes with the assembly uniforms vs the same geometry flattened through the plain
shader): 43.5 dB, so the part mode shapes leaves as the plain path does. Against the grown culm: covered pixels +3%,
mean colour within 1% (blue 3% lower). Not drawn by VegetationField3D yet: it waits for `mesh_set_parts`.
