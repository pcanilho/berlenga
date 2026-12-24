# Video memory budget for path-traced scenes

Goal: a whole-scene video memory budget for path tracing, category by category, set from what shipped path-traced
and dense-foliage titles and engines use (not from a round number), and the reductions that bring the meadow (grass
bench, bamboo shot) under it with the same traced frames. Measured with `RD_MEMORY_REPORT=N`, whose
`RD memory categories` line (below) is the input for the precheck VRAM gate.

## What shipped titles and engines use (newest first)

Totals measured on a 24 GB RTX 4090 overstate need: id Tech and Northlight size their texture pools to the card. The
better guide is the smallest card each title runs path tracing on, plus the few published per-category numbers.

| Source | Scene, settings | Number |
|---|---|---|
| NVIDIA RTX Mega Geometry 2.0 (Tom's Hardware, 26 Sep 2026) | Zorah sample, 1.6 billion unique triangles | Default budgets: 2 GB acceleration structures, 2 GB streamed geometry, 4 GB material textures; 1.5 GB of mesh data resident in the courtyard view at 4K DLSS Q on an RTX 5090; needs a 10 GB card |
| Real-time Path Tracing of Massive Dynamic Foliage (NVIDIA, HPG 2026, DOI 10.1145/3820021) | tens of millions of animated plants, 1440p upscaled to 4K on a 4090 at 60 fps | Clustered LOD, opacity micromaps, partitioned TLAS; rigid past an animation cutoff |
| Ray Tracing Massive Amounts of Animated Geometry (AMD, HPG 2026, DOI 10.1145/3820014) | 25,000 swaying plants | 80 GB of per-copy BLASes down to 1.7 GB with shared rest-pose pieces in tetrahedral cages |
| Doom: The Dark Ages path tracing (pcoptimizedsettings / Hardware Times, 2025) | 4090 | 1440p: 11.5 GB raster, 14 GB path traced (+2.5 GB for PT); 4K with upscaling 13-14 GB |
| Indiana Jones and the Great Circle, NVIDIA developer blog (2025) | Peru jungle, 26.9 M ray-traced triangles, swaying and trampled vegetation | All BLASes 1027 MB, 606 MB after compacting the dynamic ones (refit only, never rebuilt); OMMs within 128 MB a map. "Full path tracing on 12 GB GPUs" |
| Indiana Jones official requirements | full ray tracing | RTX 4070 (12 GB) and up; 1440p PT on the 4090 measured 16 GB with the texture pool at its top setting (pcoptimizedsettings) |
| Unreal Engine ray tracing performance guide (5.6/5.7 docs, read 13 Dec 2026) | | Only BLASes the TLAS references stay resident (soft pool); WPO in ray tracing only within a radius of the camera (120 m); instanced foliage has no WPO in ray tracing by default because each displaced instance needs its own BLAS; culling by distance (300 m) or solid angle (1 degree) |
| Alan Wake 2 vegetation (Remedy, GDC 2024, Kandar) | forest, 4,700 animated trees and plants | "One BLAS per variant LOD": 3 or 4 animation variants per large tree, instances share them in raster and ray tracing; all skinned vegetation vertices 80 MB on PS5 (2 GB before compression and variants) |
| Cyberpunk 2077 path tracing (Chips and Cheese, 2023) | 1080p internal | 7.1 GB allocated in total: 4.91 GB multi-use buffers, 2.81 GB textures, ray tracing allocations "barely over 400 MB" |

What these share: ray-traced geometry is a few hundred MB to 2 GB, and it is shared. Animated plants are traced
from a handful of shared variants (Alan Wake 2), from shared rest-pose pieces in cages (AMD), or refitted in place
and compacted (Indiana Jones), never copied per instance per frame. Geometry far away or small on screen leaves the
ray-traced scene or drops to coarse levels (Unreal culling, Mega Geometry LOD). No shipped PT title needs more than
a 12 GB card at 1440p with upscaling.

## The budget

Target: the meadow at 2560x1440, DLSS RR at 0.75 scale, Ultra, fits a 12 GB card with 2 GB to spare for the
system. Each line is the ceiling a category may use; the sum is about 10 GB.

| Category (`RD memory categories` key) | Budget | Why this number |
|---|---|---|
| `blas` + `blas_captured` + `tlas` | 1.5 GB | Indiana Jones 0.6 GB for a 26.9 M-triangle jungle; Mega Geometry's 2 GB default ceiling for a 1.6 G-triangle scene |
| `rt_geometry` (merged copies, captured vertices, previous positions, cages, OMM data) | 1.0 GB | Alan Wake 2 80 MB of animated vegetation vertices; Cyberpunk's RT allocations 0.4 GB in total |
| `mesh` + `multimesh` (raster mesh data, LOD indices, records) | 1.5 GB | Mega Geometry 2 GB of streamed geometry for Zorah; 1.5 GB resident in its densest view |
| `textures` (not render targets) | 3.0 GB | Cyberpunk 2.81 GB; Mega Geometry 4 GB default |
| `render_targets` (incl. DLSS inputs, history) | 0.5 GB | measured 0.34 GB at 1440p out, 1080p internal |
| `pt_state` (reservoirs, caches, light lists, material pool) | 0.3 GB | measured 0.15 GB |
| `scratch_staging` (BLAS/TLAS build scratch, TLAS instance staging) | 0.4 GB | measured 0.36 GB |
| `allocator_free` (space inside allocator blocks) | 10% of allocations | measured 9% (1.9 GB) |
| `outside_allocator` (driver, pipelines, DLSS/NGX, swapchain) | 2.0 GB | measured 1.8-1.9 GB |
| `unattributed` (buffers nobody named) | 0.1 GB | every large buffer must say whose it is |

## Where the meadow's memory goes (4090, 14 Dec)

Build B (dde94124, Mega Geometry stack), bamboo/meadow PT at 2560x1440, DLSS RR 0.75, frame 10200 then 10500:

| Category | Frame 10200 | Frame 10500 | Budget |
|---|---|---|---|
| Captured merged plants: BLAS | 5.49 GB (700) | 9.68 GB (1922) | |
| Captured merged plants: vertices + previous positions | 5.81 GB | 9.17 GB | |
| Rest-pose merged plants: BLAS + vertices + indices | 3.45 GB (2606) | 3.50 GB | |
| All acceleration structures | 8.59 GB | 12.78 GB | 1.5 GB |
| Unnamed vertex / index / storage buffers | 2.37 GB | 2.37 GB | 0.1 GB |
| Textures (render targets) | 0.75 GB (0.34) | 0.75 GB (0.34) | 3.0 (0.5) |
| Process total | 22.8 GB | 29.3 GB (over the 24 GB card, spilling) | 10 GB |

Build A (bc9ff6ff, main), wood scene with OMM, frame 14340: 16.2 GB. Merged MultiMesh copies (6564 entries) 1.79 GB
BLAS + 1.58 vertices + 1.11 replicated attributes + 0.54 replicated indices + 0.46 previous positions = 5.5 GB.
Unnamed index buffers 4.47 GB in 3763 and unnamed vertex buffers 3.46 GB in 1846: 8 GB nobody could attribute.

Textures and render targets are within budget. The overrun is geometry, all of it copies:

1. **Captured plants are copied per tile.** Every wind-animated MultiMesh (grass tile, bamboo grove) traced in view
   bakes its captured `vertex()` output into its own vertex buffer and its own fast-build BLAS: about 5 MB of BLAS and
   4.4 MB of vertices an entry. 1916 of 1922 entries were held by the update budget (`dynamic_held=1916`), so they hold
   a frozen pose that a shared rest mesh would give for nothing. This is what Unreal turns off by default for instanced
   foliage, and what Alan Wake 2 (variants) and AMD (cages) share instead. The entries grow without bound because the
   resident budget never evicts traced entries (the soft limit); PR 451 (Mega Geometry thread) caps them and moves the
   far ones to tetrahedral cages.
2. **Rest-pose plants are copied per tile too.** Static merged MultiMesh BLASes (`multimesh_merged_blas_max_triangles`
   65,536) bake every record's triangles into a BLAS of their own: ~2600 tiles, ~1 MB each. Traced as TLAS instances
   over the shared mesh BLAS instead (cap 256), the 8 Dec 4090 run saved 4.9 GB of peak, but the 9 Dec judge measured
   +6.1 ms frame cost outside the trace (the TLAS work for the extra instances), so the cap stayed.
3. **Merged copies replicate attributes and indices** per record on main (1.65 GB in the wood scene). The Mega
   Geometry branch reads them from the source mesh instead (7 Dec, 92 dB, lavapipe buffers 1607 -> 966 MB); main
   does not have it yet.
4. **8 GB of unnamed mesh buffers** in the wood scene, 2.4 GB in the meadow: the RD report could not say whose they
   were. Now named (`Mesh vertex`, `Mesh index`, `Mesh LOD index`, `MultiMesh records`, ...), with the mesh's resource
   path in the largest-buffer list.

## The wood scene's mesh data (lavapipe, 14 Dec)

The 8 GB of unnamed vertex and index buffers in the 4090 wood scene are raster mesh data: the deer wood (grass bench
`--deer-wood=0`, raster, 480x270) holds 5.4 GB of `mesh` (vertex 1.75 GB, attributes 1.74 GB, indices 1.40 GB, LOD
indices 0.50 GB in about 1000 meshes). The largest are single tree variants from `TreeGenerator.make_stand` (2 or 3
variants a species, instanced by VegetationField3D): 17.7 M vertices and 18.7 M triangles each at LOD 0, already
compressed, about 620 MB a variant with its LODs. That is the real-leaf close-up detail Paulo kept on 4 Dec; the
memory comes from every leaf being its own geometry in the variant's buffers, all LODs resident all the time.

What engines do with that much detail per tree:
- Unreal 5.7 Nanite Foliage builds a tree from instanced parts (Nanite Assemblies: leaves, twigs, branches placed by
  transforms). Epic's example tree went from 3.5 GB to about 29 MB on disk, and its streaming memory in one view from
  about 36 MB to 2.7 MB.
- RTX Mega Geometry 2.0 and Nanite stream cluster LOD pages into a fixed pool (Zorah: 31 GB of mesh data, 1.5 GB
  resident at 4K).
- Alan Wake 2's largest trees are 96,000 to 110,000 vertices at LOD 0, with 3 or 4 variants.

So the lever is in the tree generator and the mesh pipeline, not the path tracer: leaf and twig parts as instanced
assemblies inside a variant, or cluster LOD pages streamed into a budget. Routed to the trees thread and the
GPU-driven geometry thread (PR 441's cluster LOD); not built here.

## The valley, view after view (4090, 23 Dec)

The landscape bench path traced (1440p, DLSS RR 0.75), jumping through 12 views and resting in the last. The process went
from 9.5 to 21.6 GB and the GPU was lost. Nothing leaked: the engine held 14 to 18 GB. The rest was holes in the
allocator's blocks, 0.45 GB growing to 6.5 ([gpu-memory-holes](gpu-memory-holes.md)).

Of the 17.0 GB of a rest with its plants hidden, 2.3 GB were storage buffers without a name. Now a buffer or texture made
without one reports the file and line that made it, so that no sum is nobody's. Whose they were,
and what became of them (the first row's size from that launch, the others' from a raster run of the same scene on
lavapipe):

| Buffer | Held | Now |
|---|---|---|
| Plants' record lists for the cull, and each record's cascade in a second list as long | 4 x 128 MB | the cascade in two free bits of the record, no second list; as long as needed, not the next double, and given back when 600 renders needed under half |
| Instance buffers of bakes and height maps, one each, as long as the largest shadow pass needs | 292 MB in 212 | one, which each adds its elements to; what no frame used for 240 frames goes |
| The caustics grid's vertices and indices | 32 MB a water | one patch of 32 x 32 quads drawn in instances, 12 KB |
| The caustics map's two empty channels | 16 MB a water | gone |
| The prints' two fields (main and near) of one ground | 170 MB | 32 MB until they are used: next section |
| MultiMesh instance state, particles | 216 MB | in use |

Budget: 10 GB with plants, 8 without: the meadow's lines, with 2 GB of meshes. `tools/vram_gate.py LOG --scene valley`
judges the process total too.

## Ground prints: made on first use

A deformable ground keeps two fields of 512 x 512 texels (`GroundDeformGPU`: 32 m around the camera, and a finer 8 m).
The report named their buffers by line only, and the largest was not the standing water it was taken for:

| Per field | Held | On dry, firm ground now |
|---|---|---|
| Kept tiles: prints the field has moved away from, 1,024 tiles (`max_cached_tiles`) | 48 MB | room for the tiles in use, doubling from 16 (0.8 MB); none until the first is kept |
| Standing water, its flow and its clay | 18 MB | none until water can stand: the first rain, seepage, `add_water`, or a kept tile that carries some |
| Waves in liquid mud | 4 MB | none until a step runs them |
| The field itself, slumping, read back, cover | 16 MB | the same |

Snow's kept tiles (16 MB) work the same way.

- The shader is one pipeline for both cases. A push constant says whether the water is there; a missing one reads as
  zero, which is what the cleared buffer held. So the first rain compiles nothing: it makes and clears two buffers.
- The kept tiles grow as a dynamic array does: twice the room, the old tiles copied over on the GPU. A slot is taken
  from the lowest free one, so room follows the tiles held, and it grows seven times at most.
- Once made they stay until the field is made anew: the ground that had rain will have it again.
- Sparse textures (Vulkan sparse binding) were the alternative for the kept tiles. Binding pages is a queue operation of
  its own, is missing on many phones, and saves nothing over a buffer whose slots are filled from the front.

Measured on lavapipe with `docs/bench/ground -- --test=buffers` (soil, both fields; buffers with the bench's own patch):
209 to 70 MB dry, 4.5 MB for the kept tiles of 64 prints, 36 MB with the first water. The 64 prints and the 3 l of water come back
from the kept tiles as they were. The step that makes the water's buffers took no longer than the steps around it.

## Reductions, largest first

| Lever | Category | Expected | Owner / state |
|---|---|---|---|
| Captured plants: cap + cages past the budget (Paulo's pick, 7 Dec) | blas_captured, rt_geometry | -15 GB on B at frame 10500 | Mega Geometry thread, PR 451 |
| Rest-pose plants traced as instances without the TLAS cost: merged tiles only where a tile's records are tiny (pebbles), instances elsewhere with GPU-written TLAS records (RTXPT 1.9; built on the cluster-LOD stack, off, not on main) so the extra instances cost no CPU | blas, rt_geometry | -3.3 GB | this thread, after the attribution run |
| Merged copies read source attributes and indices | rt_geometry | -1.6 GB (wood) | Mega Geometry branch b19f2f864a; port to main |
| Wood: tree variants of 18 M triangles each, all LODs resident (5.4 GB mesh on lavapipe) | mesh | toward the 1.5 GB mesh budget | trees thread + PR 441 owner: instanced leaf/twig assemblies or streamed cluster LOD |
| Ray-geometry LOD for plants by screen-space error (NVIDIA HPG 2026 foliage: 1 px near, 4 px far; Unreal solid angle 1 degree) | blas, rt_geometry | to be measured | after PR 451; Mega cluster LOD |
| Allocator: free space inside blocks 1.9 GB (9%) | allocator_free | to 10% of a smaller total | follows the geometry cuts |

## Measuring

`RD_MEMORY_REPORT=N` prints, every N frames, one line a gate can parse:

```
RD memory categories (MB, frame F): process=... outside_allocator=... allocator_free=... render_targets=... textures=...
  blas=... blas_captured=... tlas=... rt_geometry=... mesh=... multimesh=... pt_state=... scratch_staging=...
  other_buffers=... unattributed=...
```

(one line in the log). `RT_MEM_STATS=N` adds the merged MultiMesh triangle counts (`merged_mtris`, `used_mtris`,
`captured_mtris`).

## Sources

- NVIDIA, "Path Tracing Optimizations in Indiana Jones: Opacity MicroMaps and Compaction of Dynamic BLASs", 2025.
- Tom's Hardware, "Nvidia's RTX Mega Geometry 2.0 streams ray-tracing geometry into VRAM on demand", 26 Sep 2026.
- van Antwerpen et al., "Real-time Path Tracing of Massive Dynamic Foliage", HPG 2026, DOI 10.1145/3820021.
- Gruen et al. (AMD), "Ray Tracing Massive Amounts of Animated Geometry", HPG 2026, DOI 10.1145/3820014.
- Epic Games, "Ray Tracing Performance Guide in Unreal Engine" (UE 5.6/5.7 documentation).
- K. Kandar (Remedy), "Large Scale GPU-Based Skinning for Vegetation in Alan Wake 2", GDC 2024.
- C. Lam, "Cyberpunk 2077's Path Tracing Update", Chips and Cheese, 2023.
- pcoptimizedsettings.com, Doom: The Dark Ages path tracing guide (2025) and Indiana Jones optimisation guide; Hardware
  Times, Doom: The Dark Ages path tracing VRAM usage (2025).
- PCGamesN, Indiana Jones and the Great Circle system requirements (Dec 2024).
