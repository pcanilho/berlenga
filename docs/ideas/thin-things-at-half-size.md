# Thin moving things at a low DLSS scale (24 Dec 2026)

Asked: path tracing the meadow at DLSS scale 0.5 instead of 0.75 takes 26 ms instead of 35 on the 4090, but about 1 in 4 of the
small blown leaves stay, against 2 in 3. What in the upscaler's inputs is to blame, and what should change?

## What the sources say
- DLSS Programming Guide 310.6 (NVIDIA, 31 March 2026):
  - 3.6.4: a thin feature needs its motion vectors at every pixel it touches, not only where a sample hit it; else the history there
    follows the background.
  - 3.6.2: motion vectors at the render's size are not to be dilated, DLSS does that itself.
  - 3.15: the Bias Current Color mask, once meant for small particles, is not for the current models.
  - 3.5: texture mip bias = log2(render / display) - 1.0. Where that flickers, a weaker bias, but never above log2(render / display).
- DLSS Ray Reconstruction Integration Guide (August 2026), 3.4.10 and 3.4.11: the transparency layer and Color Before Transparency
  help particles that are blended over the traced picture. The leaves are opaque and traced, so neither applies.
- TressFX, HairWorks and Unreal's hair draw a strand at least a pixel wide and lower its cover to match ([hair.md](hair.md)).
- Nothing newer on leaves was found: "Real-Time Path Tracing of Massive Dynamic Foliage" (van Antwerpen et al., HPG 2026) speaks of
  opacity micromaps for far detail; its abstract does not mention upscaling.

## What the engine does (measured on lavapipe, `LeafFall3D`, path traced, one sample)
- Motion vectors: every leaf that a ray hits carries its own, against its true path within 0.1 pixel (median) at 960x540, and 0.02 to
  0.08 at half that. No leaf that was seen had the sky's.
- Guides: a leaf writes albedo, normal, roughness, depth and specular motion as any opaque surface does.
- What is missing is the hit: at scale 0.5, about 1 in 6 of the leaves had a ray on them in a frame. No input can hold a leaf that five
  frames in six do not contain. So the leaf is drawn a pixel wide (`LeafFall3D.min_pixels`, #881), and 4 in 5 are hit.
- Left over from 3.6.4: in a frame that misses such a leaf, its pixel carries the background's motion. If the 4090's pictures show smears
  behind the leaves, the next step is the leaf's motion at every pixel it touches.
- Texture bias: log2(scale) - 0.5 with any temporal upscaler (`RenderSceneBuffersRD::update_samplers()`, Godot's own value), half a
  step softer than NVIDIA asks and inside the range it allows. It does not decide whether a leaf is hit. A 4090 A/B decides.

## Comparing on the same leaves
`docs/bench/grass --shots` has two keys for this: `--go` lets the clock run, after a still and through `--realtime`'s timed frames, so
that one launch takes several moments in motion, and `--leaf-pixels=N` sets `min_pixels` for a shot, held ones too. `--set` of the
texture mipmap bias now works per shot. Without `--go` the timed frames show a scene that stands still, as they always have: wind,
clouds and leaves stop with the clock. The log's GRASS_CLOCK line says which it was.
