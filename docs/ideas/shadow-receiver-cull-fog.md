# Hidden shadow casters under volumetric fog

The hidden-caster cull (`directional_shadow/cull_hidden_casters`, `gpu_driven/shadow_receiver_mask`) leaves out
the casters whose shadows land only where the camera sees nothing (Bittner, Mattausch, Silvennoinen and Wimmer,
"Shadow Caster Culling for Efficient Shadow Mapping", I3D 2011). Until now it was switched off whenever the
volumetric fog was on, because the fog reads the cascades in the air in front of the depth, not only on surfaces.
The meadow has fog on, so every cascade drew everything in its box: the census (fork/shadow/meadow-shadow-census-9dec.md)
found the small Cover herbs, visible only to 7 m, drawn into all four cascades (49/45/37/6.5 M triangles after the GPU cull).

## What reads a cascade

- Surfaces, by view depth. Godot's two filters blend differently:
  - Hard filter (and the mobile renderer): a surface in cascade i also reads i+1 over the last tenth of i
    (`smoothstep(0.9 split, split)`).
  - Soft shadows (a light with a size): a surface in cascade i also reads i+1 with `smoothstep(split_{i-1}, split_i)`,
    so over the whole of cascade i.
  - So cascade i's receivers start at `0.9 * split_{i-1}` (hard), `split_{i-2}` (soft), `split_{i-1}` (no blend).
    The old bound was always `split_{i-2}`, loose for the hard filter.
- Volumetric fog (`volumetric_fog_process.glsl`): each froxel samples the cascade its own view depth picks (no blend),
  at a point anywhere in the froxel (the temporal jitter), with a linear filter.
- The screen reads the fog texture at each pixel's depth: bicubic or jittered (2 columns either way, a slice deeper),
  after the fog's own blur across (7 taps, 3 either way, when `volumetric_fog/use_filter` is on).
  The integration makes a pixel read every froxel in front of it too.

## Design

Unreal's virtual shadow maps do the same for fog: the froxels mark the coarse pages they sample
(`r.Shadow.Virtual.MarkCoarsePagesDirectional`, used by volumetric fog), so pages only fog sees still exist.
Here the froxels mark the receiver grids the same way:

1. The depth pass (MODE_DEPTH) also finds, per fog column, the farthest depth seen through it.
   The pixel's ray goes into the fog's own frustum, so the sky counts too. One shared reduction per 8x8 group.
2. A froxel pass (MODE_FOG, one thread per froxel) keeps the froxels up to the farthest depth in the columns
   around it (2 columns, or 5 with the fog's blur) and 2 slices past.
   Each kept froxel marks every mask whose view depths it overlaps, as a box: its 8 corners in world space.
3. The CPU's instance mask has no depth: with fog it marks the view frustum's air in each cascade's depths, up to
   the fog's length (8x8 tiles, 4 geometric slices, each as its box). Conservative; it still drops what can only
   shade behind the camera's side of a cascade (a low sun in front).
4. `receiver_near` follows the blend the shaders really use (above).
5. Receiver boxes (the CPU's instance boxes, the GPU's transparent boxes) are cut to the part of the view the
   cascade serves: their view-space bounds clipped to its view depths and to the frustum's width there. The meadow
   showed why: a `shadows_disabled` weather overlay with a 10,000 km box was a transparent receiver and marked every
   cell of every grid, so nothing was ever culled. Transparent surfaces that take no shadows or no light
   (`shadows_disabled`, `unshaded`) are no longer receivers at all.

Switch: `directional_shadow/cull_hidden_casters_in_fog` (default on; off = the old behaviour, nothing culled to
receivers with fog). Orthographic cameras get no masks with fog.

## Limits

- Temporal reprojection: a froxel blends history from where it was last frame. A froxel hidden last frame and
  seen now (a disocclusion) carries history from a frame that did not count it as a receiver. The column margin
  covers small moves. The proof is a moving clip, on against off, through the tile test, not only stills.
- PhysX Flow smoke (a CompositorEffect) also reads the directional cascades inside its volume, and it is neither
  an instance box nor in the depth. That is an existing gap of the cull, with or without fog. Its bounds should
  mark the masks as the transparent boxes do. Separate fix.

## Proof

- Meadow (grass bench `--bamboo-shot --weather`, fog on), mask on vs off: stills against the 16384 px reference
  and on against off (byte-identical expected), then a moving clip through perf_gate's tile test.
- Census: triangles per cascade before and after.
- 4090: meadow raster A/B, shadow pass ms.

## Results (lavapipe, meadow, 10 Dec)

- Why nothing was culled before: the fog switched the masks off; a `shadows_disabled` weather overlay with a 10,000 km
  box marked every cell; and the fog variant of the mask shader declared a binding its layout did not provide, so the
  fog pass never ran (fixed: the boxes buffer only in `MODE_BOXES`, the columns buffer in every variant).
- GPU MultiMesh shadow triangles per cascade, cull off vs on: 1782/2258/2199/591 k vs 1438/1559/1211/396 k (-32%).
- On vs off, per cascade masked alone: the far three are byte-identical; the nearest leaves 20 px at most 6/255 (green,
  on lit blade tips). Not the cause: wider receivers (4x), a 50 m transmittance reach, marking all the fog's air,
  keeping every transparent box, the plants' declared sway (below). With a 50 m reach that cascade still culls, so the
  miss is sideways in light space, over a 16th of the window (about 1 m); an 8x margin hits the 1024-cell early-out
  and culls nothing there. Cascades 1-3 masked together: byte-identical, 1808/1572/1212/396 k (-27%; the nearest
  cascade would add 5 points). So `cull_hidden_casters_gpu_first_cascade` defaults to 1 until the miss is found.
- Found on the way: the GPU cull grew each plant's box by a third of its mesh's longest side, while the plants declare
  (`vertex_motion_bound`) up to twice that (0.58 m guessed, 1.16 m declared), so swaying plants at the view's edges
  were cut (43 px with the cull off). The margin is now never less than the declared bound, as UE grows the bounds its
  instance and shadow culling test by `MaxWorldPositionOffsetDisplacement`.
- Bench pitfall: after a rebuild that changes the world cache code, two launches at once race the plant cache and render
  different scenes. Run one launch first.

## On the GPU-driven plants branch (13 Dec)

Carried onto PR 441's branch with the single-pass cascades (multi-view jobs now draw the shadow-only levels first).
Lavapipe meadow, same recipe, warm plant cache:

- Cull on vs off: byte-identical, with single-pass cascades on and off.
- Single-pass on vs off: 40 px, at most 4/255 (the rect-mapping edge rounding seen before).
- GPU MultiMesh shadow triangles, single-pass off, cull off vs on: 57/2919/2819/709 k vs 57/2546/2029/644 k (-19%).
  Main's shadow-only plant levels already took most of the 10 Dec counts.
- Pitfall: the launch that computes the plant cache still differs from one that loads it, by 49 px (at most 67/255,
  one patch). Compare warm launches only.

## The cascades kept for a second frame (23 Dec)

`far_cascades_every_other_frame` (on by default since 22 Dec) draws the third and fourth cascades every other frame, and
the masks left them out: what the camera sees next frame is not known when they are drawn. In the meadow that drew the
third cascade at twice its triangles. Unreal 5.7 turned its directional receiver mask on by default
(`r.Shadow.Virtual.UseReceiverMaskDirectional`).

`cull_hidden_casters_kept_cascades` (on) masks them for both frames. The camera may move 0.25 m and turn 1 degree until
the next frame; while it turns, 1.5 times what it turned in the last frame, up to 8 degrees, so looking around at a low
frame rate keeps them too. Past either, or when it zooms, the cascades are drawn again instead of kept. Where no mask is
made (MSAA, XR, other renderers, the masks' settings off) there is no limit but the 2 m of before. Within the limits:

1. **Seen ground goes on.** The cells grow by the move, and by the turn at the cascade's far end; the view depths too.
2. **Ground uncovered behind something near.** A growth in metres does not bound it: a step past a post 1 m away uncovers
   tens of metres of far ground. So each near pixel (one in 16) looks up to the parallax of the allowed move at its own
   depth, eight ways, and marks its own ray at the farther depths found there.
3. **Ground that enters past the frame's edge behind something near.** Nothing is seen beside it. The edge's rays mark
   everything hidden along them, down to the farthest depth seen on those rows of the frame.

Before, a kept cascade was tested for the camera's move only, though the light's culler had already cut its casters to
the view of the frame it was drawn in. The turn test covers that too.

Bench: `docs/bench/kept_cascade_cull`, a camera sliding past posts 1 to 2.4 m away, trees 25 to 200 m off. Each step is
drawn with the kept cascades' cull on and off. Pixels that differ over 24 frames:

| Camera, per frame (at 60 fps) | Growth in metres only | With 2 | With 2 and 3 |
|---|---|---|---|
| 0.2 m (12 m/s) and 0.8 degrees (48 a second) | 108 (16 frames) | 11 (16 frames) | 2, at most 9/255 |

Casters drawn there: 2,970 unmasked, 1,650 masked.

At 3 and 5 degrees a frame (a look around at 30 fps or less) no shadow is missing: 5 and 8 pixels differ by 1/255, on the one
frame where the turn starts and the cascades are drawn again. Shadow triangles sent at 3 degrees a frame, before the GPU's
culling: 19.0 M with a fixed limit of 1 degree, which drew both far cascades every frame, 14.3 M with the limit that follows
the turn, the same as with the cull off.

Both of those pictures keep the cascades, whose casters are cut to the view they were drawn for, mask or not. So `--kept`
compares with far cascades drawn every frame. At 5 degrees a frame, either way round, 4 to 15 pixels a frame differ and none by
more than 1/255: nothing is missing at the edge the camera turns towards.

A cascade drawn for one view and kept for another (a reflection probe with shadows beside the camera, a second viewport
without masks) holds to the limits by how it was drawn, not by whether the second view has masks.
