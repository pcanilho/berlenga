# Code that a scene never runs still costs registers on phones

A shader that skips a block because of a value in a buffer still holds the block. The compiler keeps room for its values beside
everything round it, and what doesn't fit is spilled: written to memory and read back for every pixel, taken or not.

Arm's engineers measured this in Godot's own scene shader
([Optimizing 3D scenes in Godot on Arm GPUs, part 2](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/optimizing-3d-scenes-in-godot-on-arm-gpus-part-2), 2025):
42 bytes of spilling "will seriously harm the performance of a shader. It should always be 0 bytes". Their cure was a
specialization constant for each thing a scene may not have, so that the driver prunes it, with the ubershader drawing until
the short pipeline is ready. That is the technique here.

## The clouds' code

`cloud_sky_inc.glsl` gives every surface the sun through a directional light's projector (WeatherMap3D's cloud shadow), the far
cloud shadow past it and the sky light under the clouds. All three left early on a value in a buffer. The pipeline now knows:
`clouds_off` (word 3, bit 24 of the Mobile renderer's specialization), set while no directional light has a projector and no
cloud sky map is published. When clouds arrive, the pipelines with their code are made as for any other change.

Counted with Arm's offline compiler for the Mali-G68 (Galaxy A35), the sea's fragment shader as a harbour without clouds or
lamps settles it, its loop of four steps under water written out; cycles, and bytes spilled a pixel:

| | arithmetic | load/store (the limit) | texture | spilled |
| --- | --- | --- | --- | --- |
| before | 155 | 310 | 39.5 | 408 |
| without the clouds' code | 146 | 258 | 34.5 | 420 |

These are all the instructions in the shader. A pixel runs only some of them, so the frame gains less than the 17%.

Forward+ keeps the code: its shaders run on GPUs with registers to spare, and its scenes mostly have clouds. The includes
take the constant from `CLOUDS_OFF`, so it is one line there if it is ever wanted.

## Counted and left out

One lookup for the four in-water steps (one view transform and cascade matrix, shared) instead of four calls of
`sun_visibility()`: 8 of 226 load/store cycles, with one cascade taken. The compiler already shares most of it.
