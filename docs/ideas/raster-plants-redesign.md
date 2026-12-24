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

## What the 4090 showed (23 Dec, `--plant-shader`, medians in ms)

| Shot | Depth and motion prepass | Sun shadows | GPU total |
| --- | --- | --- | --- |
| base | 33.0 | 12.7 | 55.6 |
| rest (no plant motion) | 19.2 | 5.3 | 32.8 |
| lean (few vertex outputs) | 31.1 | 12.8 | 53.6 |
| rest, lean | 17.6 | 5.5 | 31.2 |
| fallback code left in | 36.7 | 12.6 | 60.1 |

- The motion worked out per vertex costs about 21 ms of the 55, the largest share. Vertex output space costs about 2.
- About 23 ms stay with no plant motion at all: triangles and what every vertex does. Only steps 4 to 6 reach them.

**Correction.** The instruction counts under steps 1 to 3 are for a pass without motion vectors. Counted with its fragment
stage (a vertex shader compiled alone loses the outputs nobody reads, last frame's position among them), the motion
prepass has 4,226 instructions for bamboo twigs and 3,862 for grown leaves: two poses, and both again in the second
`vertex()` call kept for draws that changed.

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
   - Work, built: a part's own transform comes from its record (`ASSEMBLY_PART_MATRIX`), not from an inverse per vertex.
     A leaf's flutter phase is a hash of its pivot, which turns the last bit of a matrix into another phase, so only
     rounding kept copies of a plant out of step. The phases of leaves and branches now carry the plant's own number.
   - Work, built: the CPU knows per draw whether a MultiMesh changed since last frame, so an unchanged one draws with a
     pipeline that has no test and no second call (`rendering/gpu_driven/motion_specialization`): twigs 4,226 to 2,739
     instructions, grown leaves 3,862 to 2,530, memory reads per vertex 53 to 29 and 55 to 30.
   - Work, built: what presses a plant (trample map, ruts, snow) sits under one branch, and the trample map is read only
     in the area that holds any press (`grass_trample_live`, exact: outside it every read is zero). The path of a vertex
     nothing presses, motion prepass: twigs 2,739 to 2,145 instructions, grown leaves 2,530 to 1,948, four memory reads
     fewer. The whole shader grows by about 5 percent.
   - Work, built: the instance state carries a plant's mean bend and its sway's envelope, along and across the wind. The
     two waves of a sway sum to one wave at their mean rate times that slow envelope, exactly, so an organ adds only its
     own phase. A leaf's twist turns its normal alone (every vertex lies on the axis it turned about, so that rotation
     moved nothing), and only where the pass shades. Depth passes, one pose, state valid: 1,308 to 1,189 instructions (RADV, navi31).
   - Work, built: a leaf's own motion, on plants and trees, fades out below a quarter of a pixel, or half a texel of the sun's
     shadow map being drawn (`SHADOW_TEXEL`), so last frame's pose and the shadow passes skip it.
     Unreal's Nanite Foliage stops a plant's animation by its size on screen (5.7: under a tenth of it). The normal keeps
     turning at any distance, or far leaves would stop twinkling.
   - Outputs: clip distances only in the shadow cascades' version (built: the others also lose a second copy of the
     vertex function, half the leaf depth shader's SPIR-V); tangent and binormal packed; per-plant values read by
     instance in the fragment stage, not interpolated.
4. **Rigid parts.** A leaf shoot moves as one body: its wind is worked out once per part record in compute (the instance
   state, one level down), and the vertex shader is a transform, as for any static mesh. Leaf flutter stays per vertex
   only while it is wider than a pixel, near the camera.
5. **Clusters for rigid parts.** With one transform per part, cluster bounds and cones hold, so parts can use cluster
   culling, the LOD hierarchy with foliage cover (`mesh_set_cluster_foliage_cards()`), the visibility resolve and the
   software rasterizer. All of these skip plants today.
6. **Far plants.** Merged parts, then bricks or the present impostors, by error.

Steps 5 and 6 are the large part. They start once the launch shows what remains after `rest,lean`.

## Preparing the rigid parts (step 4)

**Which plants have parts.** Tree and shrub leaf shoots (18 prototypes a tree) and bamboo twigs (24). Herbs, ferns and
grass-like plants have none; their weight runs along every stem and leaf, so only `rigid_sway` makes them one body.

| Part | Moves today | Rigid? |
| --- | --- | --- |
| Tree and shrub shoots | leaf flutter along the normal, from 1.4 m/s | yes, but for the flutter |
| Bamboo twigs | the culm's bend, by a weight that rises along each twig and leaf; each card swings and twists | not yet |

**Bamboo's weights are wrong at the joints, with or without this step.** The culm's weight is its height over the
culm's; branches start at 0.3, twigs at 0.6 and leaves at 0.85, wherever they attach. At 7 m/s (mean lean, no sway, one
culm of 10.8 m) a branch's base stands a median 49 cm off its culm, a twig's base some 15 cm off its branch, and a twig
is drawn 32 cm longer. The usual hierarchy has a child inherit its parent's motion at the joint (Pivot Painter 2, the
bone parts of Nanite Foliage): branch, twigs and leaves all take the culm's weight at their node. That closes the joints
and makes each twig rigid, one weight a record (its custom data's red channel). Built on a branch of its own.

**How far rigid motion is from today's.** Once the joints are closed, not at all for the bend: a twig has one weight, so
one rotation. What stays per vertex is the card flutter, and the cards' shrinking with distance, which only moves
vertices towards their pivots, so a part's bounds still hold.

**Memory.** A culm has 945 twig records (403,000 vertices, against 36,000 of its own). A posed transform per record would
take 48 bytes a frame, two frames: 91 KB a culm, 91 MB for a thousand. It is not needed: every twig's motion is the
culm's one rotation by its own weight. The instance state already holds that rotation's terms, so a part needs only its
weight, 4 bytes a record, stored once per mesh variant. Culling and the vertex shader work the transform out from the
two, as Nanite's assemblies apply theirs during culling. Trees with bones read the bone's transform instead, from the
MultiMesh's own records (`bones_per_instance`), which the tracer's bone parts also use.

**Shared with the tracer.** Its switch to rigid parts compares the joints' opening with half a pixel
(`bone_parts_take()`), which holds for raster too, but it keeps near plants as skinned captures. Raster has to switch at
the same distance, or the two differ up close. Merged bone levels live on the CPU only and would need uploading.

**Cover far away.** Plain edge collapse stripped a lone spruce of its needles by 300 m (3,028 covered pixels against
7,692), so trees opt out of cluster LOD today. Step 5 turns it back on per mesh only once the cover-keeping option passes
on spruce and birch at 300 and 700 m.

## Shared with other work

- Traced plants (mega-geometry-forest.md) already pose rigid parts per bone and merge bones by error. Step 4 should use
  the same part transforms, so raster and path tracing move alike.
- The sun shadow passes run the same vertex shader and gain from steps 1 to 4 as they are. Which plants a cascade draws
  is separate work.
- Plant meshes and their card ranks stay as the generator writes them; step 5 needs shoots flagged as rigid.
