# Reflection probe faces without a depth prepass

Setting `rendering/reflections/reflection_probes/no_depth_prepass_max_size` (512 px by default, 0 turns it off).
Forward+ only.

## The problem

A probe with `UPDATE_ALWAYS` drew each face twice, first the depth of every object, then its colour. A depth prepass
saves the shading of hidden pixels, and a face of 256 x 256 has few pixels to save. What it costs is the processor's
work to record every object a second time. In a night street scene with one such probe, two faces a frame hold about
670 objects, and recording them took longer than recording the main view.

## What others do

- Unity's URP skips it for reflection probes: "Depth priming is ignored when rendering a reflection probe in URP"
  (https://issuetracker.unity3d.com/issues/depth-priming-is-ignored-when-rendering-a-reflection-probe-in-urp). Its manual
  puts the gain down to "the number of overlapping pixels and the complexity of the pixel shaders" (Unity 6000.7).
- Unreal chooses what goes into its early depth pass by project (`r.EarlyZPass`: none, opaque only, everything).

No talk from 2024-26 on probe capture was found that says otherwise.

## What it does

In a face up to the size of the setting, a surface that never discards a pixel is drawn once, testing and writing depth
in the colour pass. That is one more kind of pipeline (`PipelineKey::own_depth`), compiled ahead with the others.

These still go through the prepass (`GeometryInstanceSurfaceDataCache::depth_first`):

- Alpha scissor, alpha hash and `discard`. Their colour shaders ask for early depth tests, which are only right after a
  prepass: a pixel that is then discarded would write depth and hide what is behind the hole.
- Surfaces that lay down depth for a colour drawn in the transparent pass.
- Surfaces fading by dither, and MultiMeshes, whose instances may fade one by one.

An opaque material that uses stencil keeps the prepass for the whole face, as in the main view.

While the specialised pipelines compile, the general (uber) shader draws. It culls by `discard`, which has the same
problem, so for these draws the cull mode stays in the pipeline.

## Which faces share a frame

With `update_always_faces_per_frame` below 6 the faces used to go in fixed order, so opposite ones shared a frame. Along
a street or a train both of those are full and the others nearly empty: one frame in three cost over twice the mean. The
faces are now shared out by the objects each held when it was last drawn, the fullest first, to the turn with the least
so far (Graham's longest processing time rule, 1969). The split is kept until another would make its fullest turn a
tenth lighter, so that faces are mostly drawn at even intervals.

In the scene below, the probe's costliest frame of each block went from 2.3 to 1.4 times the mean (blocks of 20 frames
before and of 6 after, which favours the second a little).

## Bench

`docs/bench/probe_faces`: a mirror ball among 60 boxes and pairs of cards with each kind of transparency and fade. The
pictures with and without the prepass are identical, also with `--stencil`, while
the uber shaders draw (`--early`) and with two faces a frame (`--faces=2`).

A night street scene with one probe, two faces a frame, drawing skipped in the driver so that only processor time is
left (4-core cloud machine, median of the frames measured, one launch each): the probe's share of the render thread went
from 4.4 to 3.0 ms, while parts of the frame that had not changed were about a tenth faster in the second launch.
