### Fixed
- Direct3D 12: lights cast shadows again. The kept shadow maps asked for unordered access beside depth, which Direct3D refuses, so no shadow map was made.
- Direct3D 12: variable rate shading takes effect. The rate image was never bound, was created as a render target (not allowed for a rate image), and was laid out in 8x8 tiles on devices with 16x16.
- Direct3D 12: MultiMeshes are culled with the shaders the device can run. The shared cull reads buffers by address, which Direct3D shaders can't, so its pipeline failed at every start.
- Direct3D 12: clearing a part of a buffer works from any 4 byte offset. The clear made a raw view, which must start at a multiple of 16 bytes.
- Direct3D 12: a pipeline's depth bias is no longer set and then zeroed.
- `Viewport.vrs_texture`: the documented colors give the documented rates. `#555500` shaded at 1x1 instead of 2x2 and `#aaaa00` at 2x2 instead of 4x4, on every driver.
