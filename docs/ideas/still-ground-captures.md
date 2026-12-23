# Still ground keeps its traced geometry

## Problem

On the 4090 the path traced valley spends about 3.2 ms a frame outside the trace on its geometry: captures of
`vertex()` 0.7, acceleration structure builds and the cage transforms 1.9, gathering and merging 0.6. The camera
stands still and nothing on the ground moves, yet every frame 60 to 70 surfaces were captured and refitted and about
2,770 more waited for a place in the budget, close to the landscape's 2,845 pieces.

A captured surface is captured again when an input its `vertex()` reads changes. The terrain reads the
`GroundSurface3D` globals: the field's map, its rect, the ripples. Those globals hold one stamp for the whole world,
so a change in the 32 m square round the player asked for every piece of a landscape kilometres wide. The field's
serial on the terrain's own material did the same once a second.

## What engines do

- Unreal keeps a landscape section's ray tracing geometry until its level of detail has moved past a threshold
  (`r.RayTracing.Geometry.Landscape.LODsUpdateEveryFrame`, `FractionalLODUpdateThreshold`;
  [forum, July 2026](https://forums.unrealengine.com/t/landscape-in-hardware-ray-tracing/2745488)).
- DirectX's partitioned top level structures and cluster geometry make the cost follow what changed, per part of the
  world ([preview](https://devblogs.microsoft.com/directx/clas-ptlas-preview/)).

Both tie an update to the part of the world it concerns.

## Design

- `RenderingServer.global_shader_parameter_set_region(name, region)`: outside this rectangle of world x and z, no
  `vertex()` result depends on the global. No region (the default): it reaches everything, as before.
- The capture's global stamp is split: one part for the globals without a region, one per region. A surface takes the
  regional parts only where its world bounds touch the region. A region that comes to a surface, or leaves it, changes
  its stamp once, so the surface is captured with the field and again without it.
- `GroundSurface3D` sets the regions of its field and of its ripples, 2 m past their rects. Out of sight, its region
  is empty.
- The terrain's vertices sink by the field's rect and skirt alone, so the once-a-second serial on the terrain's
  material is gone. The patch itself keeps its own.
- The builds have their own GPU timestamp, `RT Acceleration Structure Builds`.

`BERLENGA_PT_RECAPTURE_STATS=N` prints every N frames how many surfaces asked for a capture, which input asked, and
which globals changed (`*`).

