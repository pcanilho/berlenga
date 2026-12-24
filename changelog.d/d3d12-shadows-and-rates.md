### Fixed
- Direct3D 12: lights cast shadows again. The kept shadow maps asked for unordered access beside depth, which Direct3D refuses, so no shadow map was made.
- Direct3D 12: variable rate shading takes effect. The rate image was never bound, was created as a render target (not allowed for a rate image), and was laid out in 8x8 tiles on devices with 16x16.
