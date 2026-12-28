# Mesh parts that sway with their plant (24 Dec)

Setting: `rendering/pathtracing/sway_resting_parts` (on, read every frame). Continues [plant-one-blas.md](plant-one-blas.md)
and [tetrahedral-cages.md](tetrahedral-cages.md).

## Problem
Past `vertex_capture_memory_budget_mb` a plant in the wind is no longer captured: its own surface (a bamboo's culm) follows an
animated tet cage, but its mesh parts (`RenderingServer.mesh_set_parts`, the leaf sprays) have no cage, since a part is a MultiMesh
of its own, and were traced where they stand without wind. The culm bent out of its own crown. In the test below (14 m/s) the
crown was 69 % of the wind's displacement away from raster's. Neither the caged culm nor the parts had motion vectors, so the
denoiser took their movement for noise.

## What others do
- NVIDIA's forest demo gives every rigid element of a plant its bones' transform in the GPU pass that writes its TLAS record
  (`computeNodeBoneTransform3x4`, vk_forest_ray_tracing): no capture and no BLAS build. [rigid-part-trees.md](rigid-part-trees.md)
  does so for trees whose bones the CPU solves; a bamboo has none, its sway is in its shader.
- AMD's tetrahedral cages (tetrahedral-cages.md) run the vertex animation at the cage's corners only, and read each tet's
  transform off its four captured corners.

## Design
- **One bend, from the plant's own shader.** Four more points are captured with the cage's corners: a frame between the middles of
  the lower and the upper half of the parts' places. They run through the plant's `vertex()` with the inputs of the nearest stem
  vertices, so their affine is the plant's pose at the height the parts hang, whatever the shader does. Raster, the cage and the
  parts can't drift apart, and a change of the wind shader needs nothing here. Four points a plant, no extra draw.
- **The GPU writes the records** (`plant_poses.glsl`): pose times rest transform, for a part or a merged plant. Their BLASes
  are untouched. The CPU lists the entries once; slots are listed again only when one of them, a BLAS address or the set of caged
  plants changes. RenderingDevice sees mask 0 for them during the build, as with the tiny far cull.
- **Motion**: last frame's poses are kept, and each plant's movement goes to the end of the motion transforms. A row's motion
  index of -2 - pose names it; a caged copy's record finds its pose in the cage record table. No new flag bit or binding.
- **No points, no pose.** A capture whose shader is still compiling is not drawn, and its part of the arena holds whatever was
  there. Such a plant's parts are traced at rest that frame, as its culm is. Read anyway, the garbage gave matrices up to 1e36,
  which crashed lavapipe or made one frame take minutes. A plant hidden by its shader has no matrix with an inverse either: it is
  drawn at 1e-5 of its size.

## Cost
Listing the entries on the CPU takes 0.24 ms for 660 bamboos (662 merged plants, 15,888 rows; cloud CPU), and happened in 13 of
80 frames of a walk through them: when a group of plants starts or stops being caged. In the other frames the CPU does nothing
per plant. The GPU side has not been timed on a real card yet.

## Limits
- One rigid pose a plant: the parts near the top lean as much as those lower down. More poses a plant would split it into bands,
  and with them the merged BLAS.
- A far stand-in for several plants stays still, and so does a single MeshInstance3D with parts.
- A part under `tiny_far_cull_pixels` keeps its shadow and bounce rays while it has a pose.

## Checked
`docs/bench/plant_pose` compares the middle of every row of two crowns between raster and path tracing: captured, past the budget
with and without slots, and with the setting off, which must differ. Captured 1.2 px off raster, caged 1.4 px, of the 40 px the
wind moves them; with the setting off 31.6 px. `--many=5` walks through rows of bamboos that are caged from the first frame on.
`tools/precheck.sh` runs both.
