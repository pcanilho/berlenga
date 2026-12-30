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

Counted with Arm's offline compiler for the Mali-G68 (Galaxy A35), the sea's fragment shader as the harbour demo settles it, its
loop of four steps under water written out in both; cycles, and bytes spilled a pixel:

| | arithmetic | load/store (the limit) | texture | spilled |
| --- | --- | --- | --- | --- |
| before | 167.5 | 354 | 39 | 418 |
| without the clouds' code | 158.75 | 299 | 33.5 | 400 |

These are all the instructions in the shader. A pixel runs only some of them, so the frame gains less than the 16%.

On phones (30 Dec, ship demo, a lap with the code and one without) the time saved is smaller than the test can show: the sea
against passes of fixed work came out within 9% on the Galaxy S25, which is how far two equal laps are apart, and the Galaxy A35's
clock fell by half during the test. Code that never runs costs less than its share of the instructions.

Forward+ keeps the code: its shaders run on GPUs with registers to spare, and its scenes mostly have clouds. The includes
take the constant from `CLOUDS_OFF`, so it is one line there if it is ever wanted.

## Counted and left out

One lookup for the four in-water steps (one view transform and cascade matrix, shared) instead of four calls of
`sun_visibility()`: 8 of 226 load/store cycles, with one cascade taken. The compiler already shares most of it.

16-bit maths for the whole sea (every number of its own `mediump`): three to four times slower on the Galaxy S25 (52 ms for 14 to
16). The cause is unknown; the log does not say whether the pipeline without unused code was ready. Mark single values that are known to be safe, and time them on an Adreno.

## Comparing laps on a phone

A phone lowers its GPU's clock when a frame has less to do, and again when it is warm: with the sea nearly gone, the S25 still
took 26 ms a frame. Milliseconds of two laps don't compare. Divide by passes of fixed work in the same frames (the water's
FFT, tonemapping, the upscale), and play the plain lap twice to see the spread.
