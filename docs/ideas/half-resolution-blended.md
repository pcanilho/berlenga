# Blended surfaces at half resolution on phones (`render_mode half_resolution`)

Mobile renderer (issue #1313). Smoke, dust, mist and fire on blended cards overlap many times, and every layer is shaded
at every pixel. A material can ask to be drawn at half the pixels each way instead:

- `BaseMaterial3D.half_resolution` and `SmokeMaterial3D.half_resolution`, off by default;
- `render_mode half_resolution` in a spatial shader;
- `rendering/shading/half_resolution/enabled` (on) lets a project or a quality level turn all of them back, at run time too.

Frames without such a surface in view run no pass and copy nothing for it. A scene that has one builds the pipelines for
both settings while it loads, so that the setting can change in play without a freeze, and keeps room for the depth copy.

## What others do

- **"High-Speed, Off-Screen Particles"** (Cantlay, GPU Gems 3, chapter 23, 2007): a smaller target with colour and
  coverage, tested against a reduced depth, blended over the picture. Its farthest-depth reduction trades halos round
  what stands in front for smoke that creeps over its edge.
- **Nearest-depth upsampling** (Jansen and Bavoil, NVIDIA, 2011) picks, where the four small pixels round a pixel lie at
  different depths, the one at its own. Unity's HDRP offers it beside a bilinear one for its Low Resolution pass
  (`LowResTransparentUpsample`); Unreal's separate translucency does it by default at 50%
  (`r.SeparateTranslucencyUpsampleMode`).
- **Checkerboard of nearest and farthest depth** for the reduction: both sides of an edge keep a small pixel close by, so
  the upsample nearly always finds one. The gas of `PhysXFlow3D` is drawn so here already
  ([physx-mobile.md](physx-mobile.md)).
- **Lighting alone at a lower rate** (Mueller, "Smolder", SIGGRAPH 2026): Call of Duty tried volumes at half and quarter
  size and went back to full, as the upscale fought their temporal antialiasing, and shares lighting samples between
  pixels instead. That is for one marched volume. Cards are blended by the GPU, and each has its own pixels to shade.
- **Shading rates** (`rendering/vrs/mode`) shade 2x2 blocks but still blend every pixel, and an Apple GPU has them only
  as a map of the whole picture.

## How it works

1. The alpha list holds these surfaces last, sorted among themselves.
2. After the opaque pass its depth is copied, as it is for any shader that reads it.
3. **Render Transparent (Half Resolution)**: a pass of its own. A triangle writes the reduced depth, then the surfaces are
   drawn with their usual shaders into RGBA16F, cleared to nothing. `SCREEN_UV`, `VIEWPORT_SIZE` and soft edges see a view
   of that size.
4. The usual transparent pass draws the others, then one triangle lays the half-size picture over it: colour added,
   picture dimmed by coverage. Where the four small pixels lie at the pixel's depth (within 5% of the distance; under an
   orthographic camera, of the one at which a 75 degree view is as tall) that is
   one filtered read; at an edge, those at its depth, or else the closest one.

Both passes only touch the part of the screen that the surfaces' boxes cover. Vertex shaders and billboards may leave
their boxes, so those take the whole screen.

The pass comes before the transparent one, not after it, so the picture leaves the tile memory no more often than for any
shader that reads the depth.

## What it can't do

- Be sorted with other transparent surfaces: it lies over all of them, and only opaque surfaces hide it.
- Hold more than a colour and one coverage: `blend_mix`, `blend_premul_alpha` and `blend_add`, not `blend_mul`,
  `blend_sub` or `blend_oit`. Nor alpha scissor or hash, depth writes, stencil, `POINT_SIZE` or wireframe. A shader that
  asks for it with one of these is told once, and drawn at every pixel.
- Fine detail: a sharp flame or a leaf goes soft. It is for what is soft already.
- Add alpha to a transparent background with `blend_add`.
- Reflection probes and debug views draw every pixel. Forward+ and Compatibility ignore the mode.

## Cost

`docs/bench/half_resolution -- --measure`, 40 soft lit cards that fill most of 1280x720, on a processor (lavapipe): 37.0 ms
at every pixel, 15.6 ms at half of them each way, everything of the pass included. Not measured on a phone yet.

It adds a copy of the depth (when nothing else asked for one), a small pass with two targets to store, and one triangle
over the picture. A few thin cards cost less without it.

## Checks

`docs/bench/half_resolution --test`, in the precheck: the picture against every pixel's, behind poles one to four pixels
wide, through a ball, under an orthographic camera, on odd sizes, with MSAA, scaling, soft edges, premultiplied and added light; no pass without such a
surface; no draw waits for a pipeline when the setting changes in play; the setting off gives the picture of a material that never asked. `--measure` prints the costs above.
