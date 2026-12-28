# Thin things behind clear liquid

A pole behind or in a clear stream (`PhysXParticleFluid3D`, Render Mode Screen Space) broke into dashes on both
renderers. The liquid read the picture behind it at an offset, `normal * refraction`, whatever was there. A pole that
touches the water was moved as far as the horizon, so its own pixels showed the sky beside it.

## What others do

- [Sousa, GPU Gems 2, chapter 19](https://developer.nvidia.com/gpugems/gpugems2/part-ii-shading-lighting-and-shadows/chapter-19-generic-refraction-simulation)
  (2005), still the usual one: a fixed offset, and a mask that keeps what stands in front of the water out of it. It does
  nothing for what is just behind.
- [Mayer, Sintorn and Assarsson, JCGT 15(1), 2026](https://jcgt.org/published/0015/01/03/paper.pdf), the newest found: the
  bent ray has to land where the depth buffer says something is. Solved as a root, with the depth's tangent planes, in a
  few fetches. It fails at silhouettes and on long thin things, where it goes back to Sousa's method. Thin things are the
  case here, so the condition is taken and the solver isn't.

## What was built

`refracted_uv()` in `physx_fluid_render_effect.cpp`:

- **The bend grows with distance.** Water turns a ray by about a quarter of its surface's tilt ((n - 1) / n), so a thing
  `d` behind a surface `z` away moves by that turn times `d / (z + d)`. What touches the water stays where it is.
  `Refraction` keeps its meaning as the most anything moves.
- **The ray is followed in steps** of two pixels, 4 to 16, and ends where the depth lies between two of them. The exact
  point is then solved from that depth and read once more: if the thing isn't there, the ray goes on.
- **What it passes behind isn't taken**, nor is what stands in front of the water: the furthest point that nothing hides
  is. Next to something nearer it is read as one pixel, so the picture's filter doesn't bring that thing's colour in.
- **The tint follows the bent ray.** Past a pole that stands in the water there is more water than in front of it; with
  the pixel's own thickness the pole had a pale edge.

The scene's distance comes from the pass that composes the liquid, which has it before the liquid is written into the
depth buffer, in a channel that was empty. The depth texture won't do: Mobile copies it after that write, so there the
liquid would only find itself.

## Checked

Four poles, 2.5 m behind a stream, 0.75 m behind it, 0.3 m behind its axis and at its front surface, on Mobile and
Forward+. Before, the last one was in pieces on both; after, all four are unbroken and those further back bend more.

## Cost

Two fetches more where the surface faces the camera. Elsewhere 7 to 20 fetches of one half float texture for each pixel of
liquid, on top of the 3 there were. Not measured on a graphics card yet.

## Left

Things nearer than the liquid's back but inside it are bent as if there were water in front of them only, and the ray is
turned once, at the front surface.
