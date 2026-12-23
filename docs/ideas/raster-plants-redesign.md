# Raster: wind-moved plants at the cost of static clusters (23 Dec 2026)

Every per-cluster path of the raster renderer (cluster culling and LOD, visibility resolve, software rasterizer) skips
plants whose shader moves their vertices, so a bamboo meadow gets nothing from them. This note is the plan to change
that, with what limits the pass today. Related: [gpu-driven-plants.md](gpu-driven-plants.md) (steps 1 to 5n),
[plant-assemblies.md](plant-assemblies.md), [multimesh-instance-bones.md](multimesh-instance-bones.md),
[software-raster.md](software-raster.md), [mega-geometry-forest.md](mega-geometry-forest.md).

## What limits the pass (RTX 4090, Nsight, meadow at 1920x1080 to 2560x1440)

| Pass | ms in the capture | Instructions issued | Instructions per primitive, grass prepass = 1 | Vertex warp slots in use |
| --- | --- | --- | --- | --- |
| Prepass with motion vectors (plants) | 52.4 | 10.9 G | 4.1 | 4.9% |
| Sun shadows | 11.5 | 2.6 G | 2.8 | 7.5% |
| Prepass, the rest | 3.6 | 0.7 G | 1 | 2.9% |

Captured frames run slower than normal ones (the plant prepass is about 46 ms outside a capture), so only shares and
ratios are used here. "Per primitive" uses the primitive distributor's throughput counter as the measure of primitives.

- **Not** rasterizing (0.4%), memory (0.2% of VRAM bandwidth) or shader code loading (0.1% on the L2's code and constant
  requests).
- Few vertex warps are in flight, and each issues an instruction about every four cycles, which is near what one chain of
  dependent instructions can do. Two causes fit: the chain per vertex is long, or the space for vertex outputs is full
  (the plant prepass writes some 50 floats a vertex, four of them clip distances only shadow cascades need).
- Fewer triangles did not show: a change that cut a third of the camera triangles in a software Vulkan scene measured
  level on the 4090. Whether it cut them there too was not logged.

The meadow bench's `--plant-shader` tells the causes apart in one launch: `rest` drops the vertex work and keeps the
outputs, `lean` keeps the work and drops most outputs, both together give the floor for shader changes.

## What the redesign can save

An early figure was 40 to 50 ms of the 59 ms the plant prepass (46) and sun shadows (13) take. Checked against the
counters:

- If a plant primitive cost what a grass one does, at today's triangle counts, the prepass would take about 13 ms and
  the shadows about 5: some 40 ms saved. That is the most vertex work alone can give, and it assumes vertex work is the
  whole limit.
- More than that needs fewer triangles too, and holds only if they turn out to cost time.

So 40 ms is a ceiling for the shader steps and 50 needs everything to work. Neither is a forecast until the launch above
has run.

## What shipped engines do (newest first)

- **Unreal 5.7 to 5.9, Nanite Foliage** (docs, experimental): wind moves a hierarchy of bones, not vertices, so cluster
  bounds stay tight and the fixed-function rasterizer path holds; about 100,000 bones in about 0.1 ms. Parts of an
  assembly are rigid, up to 65,000 a plant, their transforms applied during cluster culling. Animation stops below a
  screen size of 0.1. Far away, voxel bricks replace clusters where their error is lower. World position offset, our
  current way, gets a rasterizer bin per material, which the docs describe as slower, with more overdraw.
- **The Witcher 4 demo** (Unreal Fest 2025): a 41 M triangle tree of 12 parts, 2,160 part copies and 850 bones; 60 fps on
  a PlayStation 5.
- **NVIDIA, Real-time Path Tracing of Massive Dynamic Foliage** (HPG 2026): plants as rigid parts per bone; bones and
  meshes merge by error with distance; 1 px error for edge contraction, 4 px for merging.
- **CuRast** (EGSR 2026): software rasterizing in compute, see software-raster.md.

## Steps

Each step ships alone, on by default, with the same picture, and is kept only if the 4090 shows a gain.

1. **No fallback code in the leaf shader** (built): bamboo 8,355 to 1,288 instructions, tree leaves 3,551 to 622.
2. **Shared wind for plants whose parts alone read it** (built): 4 in 10 of the meadow's plant draws had none.
3. **Leaner vertices.** Which half first depends on the launch.
   - Work: matrix inverses, the per-plant powers and sway terms and the plant's tone move into the instance state; the two
     poses (this frame, last frame) share what does not change.
   - Outputs: clip distances only in the shadow cascade variant; tangent and binormal packed; per-plant values read by
     instance in the fragment stage, not interpolated.
4. **Rigid parts.** A leaf shoot moves as one body: its wind is worked out once per part record in compute (the instance
   state, one level down), and the vertex shader is a transform, as for any static mesh. Leaf flutter stays per vertex
   only while it is wider than a pixel, near the camera.
5. **Clusters for rigid parts.** With one transform per part, cluster bounds and cones hold, so parts can use cluster
   culling, the LOD hierarchy with foliage cover (`mesh_set_cluster_foliage_cards()`), the visibility resolve and the
   software rasterizer. All of these skip plants today.
6. **Far plants.** Merged parts, then bricks or the present impostors, by error.

Steps 5 and 6 are the large part. They start once the launch shows what remains after `rest,lean`.

## Shared with other work

- Traced plants (mega-geometry-forest.md) already pose rigid parts per bone and merge bones by error. Step 4 should use
  the same part transforms, so raster and path tracing move alike.
- The sun shadow passes run the same vertex shader and gain from steps 1 to 4 as they are. Which plants a cascade draws
  is separate work.
- Plant meshes and their card ranks stay as the generator writes them; step 5 needs shoots flagged as rigid.
