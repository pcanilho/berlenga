# Trees in draw blocks: one draw for a stand, not one per few trees

23 Dec 2026. Follows docs/ideas/gpu-driven-plants.md step 5k (draw blocks) and the shared part draws.

## The problem

A stand of trees cost a draw for every few trees. 400 generated trees of four species took 10,042 draws a frame, 1,600
took 37,231. Step 5k put herbs and shrubs into 32 m draw blocks but kept three kinds of species in small cells, and
trees are all three:

- species that swap to a near mesh (or grow one on demand): the swap was a node visibility range, measured from the
  cell's centre;
- species with a crown hull past `far_hull_range`: likewise;
- heavy meshes: a cell picks one level of detail, so big trees were cut into cells of 8 to 16 m to keep it near right.

Each cell then draws every surface of the tree and of each of its instanced parts (shoots, needles), once per pass and
shadow cascade.

## What engines do

- Unreal's Nanite Foliage (5.7 on) builds a tree from instanced parts (Nanite Assemblies) and culls, picks detail and
  switches to voxels per instance and per cluster on the GPU. No tree has a draw call of its own.
  <https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage?lang=en-US>
- Unity 6's GPU Resident Drawer turns every renderer with the same mesh and material variant into instanced draws, with
  LOD and its crossfade per instance on the GPU. Its manual names many copies of one mesh as the case it is for.
  <https://docs.unity3d.com/Manual/urp/gpu-resident-drawer-performance.html>
- Godot's own "The long road to a million trees" (GodotCon 2026) is about the same wall: node and MultiMesh counts.
  <https://talks.godotengine.org/godotcon-ams-2026/talk/DL7SJJ.ics> (abstract only)

All agree: batch by mesh and material over a large area, and make distance decisions per plant on the GPU. The engine
has had those per-record decisions since steps 2 to 4 (culling, LOD bands, ranges with a dithered crossfade). What was
left was to use them for trees.

## What is built

While rasterized, trees join the same blocks as other plants (`VegetationField3D.draw_block_size`, 32 m, sparse blocks
in a 4 x 4 parent). One block holds one species, variant and form:

| Form | Begins | Ends |
| --- | --- | --- |
| Far mesh | at `near_range` where a near mesh is ready | at the plant's range or at the crown hull |
| Near mesh | at the tree | at `near_range` |
| Crown hull | at `far_hull_range` | at the plant's range |

Each edge is a record range with the crossfade, so **each tree swaps at its own distance**. A cell used to swap whole at
its centre's distance. Near meshes on demand still build tile by tile; a tile whose near mesh is not ready stays in a
far block with no near edge, so no tree is missing meanwhile.

Kept in cells:

- rigged trees (TreeWind3D bones), each posed as a MultiMesh of its own;
- everything under the path tracer, whose acceleration structures are built per cell. Switching it on takes the blocks
  apart, in streamed fields and in fields placed once, and switching it off puts them back.

### Kept shadow layers

A cached sun shadow layer drew every record of a MultiMesh, since it is kept while the camera moves. With both forms of
a stand in blocks that drew each tree twice, and all past their range. Kept layers now apply record ranges from an eye
held until the camera has moved 2 m, and a page's signature includes that eye for casters that have a range edge among
their records. Cells keep their old behaviour, and so do kept layers of lamps.

### The level of detail counted the scale twice

Fields set each node's `lod_bias` to its biggest plant's scale, because the renderer picks one level for a whole small
MultiMesh from the node's scale alone. From 64 records the GPU picks per record and applies each record's own scale. So
a block with a biggest scale of 1.15 drew everything 1.15 times finer than asked, on top of each tree's scale. The new
`MultiMeshInstance3D.lod_record_scale` holds that number and is used only where one level is picked for the whole node.

`RockField3D` had the same habit and uses the new property too. Its shapes are built a unit across, so a group of
stones under a metre has a biggest scale below 1: counted twice, those drew coarser levels than asked, and groups of
boulders finer ones.

## Numbers

Lavapipe (software renderer), 160 m oak stand, one mesh per species, near meshes settled:

| 4,314 plants | Cells | Blocks |
| --- | --- | --- |
| MultiMeshes | 322 | 50 |
| Draws, camera | 4,535 | 661 |
| Draws, camera and sun shadow | 4,660 | 834 |
| CPU time to record that frame | 17.2 ms | 8.0 ms |
| Triangles, camera | 17.9 M | 11.7 M |

The picture, camera only, 480x270, against the same view with every mesh at full detail (`--no-lod`), box blurred by 3
pixels because both forms are cut-out leaves smaller than a pixel:

| | Mean of the frame | PSNR | PSNR blurred |
| --- | --- | --- | --- |
| Full detail | 73.6 | | |
| Blocks | 78.7 | 18.3 dB | 28.2 dB |
| Cells | 79.4 | 18.0 dB | 27.1 dB |

Blocks are closer to full detail on every count: each tree has the level its own distance asks for, and only trees
that are really near the swap distance are in the crossfade. In cells whole groups faded together.

Gate: the vegetation bench's `--test` (part of `tools/precheck.sh`) places four species with near meshes, tile by tile
and in blocks, and fails unless the blocks hold the same plants in a quarter of the draws or fewer, come apart under the
path tracer and go back after. `docs/bench/trees --stands --raster --draws=N` prints a real stand's draws and CPU time
(`STAND_DRAWS`) and fails past N; `--no-draw-blocks` is the reference.

## Left

- Shared acceleration structures would let blocks stay whole under the path tracer.
