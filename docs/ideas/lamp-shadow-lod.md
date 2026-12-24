# Lamp shadows pick mesh detail by their own texels

A lamp's shadow now draws each mesh no finer than a texel of that lamp's shadow map can show, as the sun's cascades
already did (`rendering/mesh_lod/lod_change/shadow_texel_lod`, on by default). It also holds when the camera draws full
meshes (`mesh_lod_threshold` 0, or the quality ladder's High and Ultra geometry rows a project sets to 0).

## Problem

An interior scene with a train, its passengers and street lamps outside spent more on lamp shadows than on any other
raster pass. A GPU capture put most of it in seven passes of about 125,000 tiny indexed draws each: the
cluster cull's output, one draw per surviving cluster of at most 128 triangles. The engine issued about 10,900 draws in all.

Two rules met there:

- The texel rule was written for orthographic projections only. A lamp's casters took the camera's LOD and nothing else.
- The project turns the camera's LOD off at High, so that close-ups draw every model whole. The camera's test was then the
  only one, and it asked for full detail: every leaf cluster of every mesh within the lamp's range, into a map whose texel
  is centimetres wide. The sun's cascades lost their texel rule the same way.

Reusing the shadow did not help because the casters really move against the lamps (a moving train, skinned passengers), so
those passes are drawn again each frame whatever the cache does.

## What others do

- Unreal Engine 5.8 documentation, [Virtual Shadow Maps](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine):
  a local light's shadow resolution follows the size of a screen pixel projected into its map
  (`r.Shadow.Virtual.ResolutionLodBiasLocal`, with a coarser bias for moving lights), and Nanite then cuts its cluster
  hierarchy for each shadow view, by that view's pixels. A light that moves, or geometry that moves through it, draws
  its pages again, so the cost of a redraw is what has to be small.
- Epic, [Virtual Shadow Maps in Fortnite Battle Royale Chapter 4](https://www.unrealengine.com/tech-blog/virtual-shadow-maps-in-fortnite-battle-royale-chapter-4):
  detail for shadows chosen apart from the camera's.
- Karis, Stubbe and Wihlidal, *A Deep Dive into Nanite Virtualized Geometry*, SIGGRAPH 2021: one hierarchy, one error test,
  any projection.
- This engine's geometry pages already cut by the lamp's own projection (`_pages_set_view()`). Cluster culled and plain
  meshes did not.

## Design

The LOD test compares a mesh's error over a distance with a threshold. For a lamp that distance is the one from the lamp,
times its projection's LOD multiplier, times view width over map texels: the error then passes when it covers no more than
the threshold in texels. The mesh takes the coarser of this and the camera's own pick, so nothing gets finer than before.

- **Clusters** (`multimesh_cull.glsl`, `cluster_lod_distance()`): the larger of the two distances, for a group and for the
  group it was refined from alike. Both sides of a boundary evaluate the same function of the same sphere, so the cut
  has no cracks. The error allowed is `cluster_lod_threshold_scale` of a texel, 0.25 by default, as for the sun.
- **MultiMesh records**: each record's band by the larger of its two distances. A level that starts at a drop distance
  (triangles the shader no longer draws from the camera's distance) is not a matter of texels, so such a mesh keeps
  the camera's bands, or its plain errors where the camera picks no LOD.
- **Whole meshes** and dual paraboloid lamps: the CPU pick, at the nearest point of the box to the lamp. A discrete level
  changes the whole outline at once, and at one texel of error a bump could be seen to go in a side by side crop, so
  lamps hold it to half a texel.
- **Dual paraboloid**: a texel is finest at the rim, where a radian covers half the map's width. The rim's figure is used
  everywhere.
- **Kept lamp layers** (still casters drawn once, then reused) go by the lamp alone: the camera's distance on the frame
  they were drawn no longer stays in them.
- **Threshold 0**: the shadow's rule holds on its own, for lamps and for the sun's cascades. The "Disable mesh LOD" debug view still
  turns everything off.

## Results

The test scene (`docs/bench/lamp_shadow_detail`), camera threshold 0, 1280x720, a 30 m floor under a lamp 6 m away, so that
shadows stretch. Rule off against on, software Vulkan, pixels that differ by more than 8 of 255 out of 921,600:

| Light | PSNR | Pixels |
|---|---|---|
| Spot | 59.9 dB | 247 |
| Omni, cube | 48.8 dB | 1,692 |
| Omni, dual paraboloid | identical | 0 |
| Sun | 57.3 dB | 60 |

What differs lies inside the soft edges of stretched shadows and cannot be told apart at three times zoom. With one texel for
whole meshes instead of half, the cube lamp gave 44.3 dB and 3,978 pixels, and a flattened bump could just be seen.

In the interior scene from the problem above, at its High quality level, the cluster cull's shadow triangles went from
23.3 million to 2.6 million a frame, and the clusters it keeps, each one a draw, from about 216,000 to 51,000. Most of
that was one seat model of 100,000 triangles. No GPU timing yet.

## Lamps and moving vehicles

A shadow can be reused when lamp and caster keep their places relative to each other, whatever both do in the world
([rigid-shadow-reuse.md](rigid-shadow-reuse.md)). That is a shadow kept in the vehicle's own space, and it only works when the
vehicle's lamps are attached to what sways: four ceiling lamps that hung still while the car rocked on its springs had every
seat redrawn every frame. A caster that passes a lamp in the world has to be drawn again whichever of the two moves, so
swapping a moving city for a moving train changes nothing there, and the cost of one redraw is what counts.

- Star Citizen gives a ship's interior its own frame of reference and moves only the outermost container
  ([Chris Roberts, GamersNexus](https://gamersnexus.net/gg/2119-chris-roberts-star-citizen-network-and-render-pipelines)).
- Uncharted 2's train really travels, around a long loop
  ([80.lv](https://80.lv/articles/the-secrets-of-the-train-level-in-uncharted-2)); the article says nothing of its shadows.
- Unreal's MegaLights (SIGGRAPH 2025) names the same limit: moving lights and objects invalidate cached shadow maps, and maps
  do not scale to many local lights, so it traces shadow rays instead
  ([slides](https://advances.realtimerendering.com/s2025/content/MegaLights_Stochastic_Direct_Lighting_2025.pdf)).
