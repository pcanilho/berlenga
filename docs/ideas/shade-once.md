# Shade each pixel once on phones (`render_mode shade_once`)

**Tried and not merged (30 Dec): no gain on phones.** The code is on the closed pull request #1226; this note stays so that nobody
builds it again unawares.

Mobile renderer. A finely tessellated, costly, see-through surface (the open sea) is drawn twice: first its varyings
alone, into textures, then one triangle over the screen that runs `fragment()` once a pixel with the varyings read back.
Setting `rendering/shading/shade_once/enabled` (on). `PhysXWaterSurface3D`'s surface asks for it by itself.

## The cost it takes away

A GPU shades in blocks of 2x2 pixels, and a triangle that covers one pixel of a block pays for four. A phone's sea is a
grid of 128x128 cells; at 1170x540 a cell is about 8 pixels wide and far fewer high, so most blocks lie on an edge and
are shaded again by the neighbouring triangle. The sea's pixel program is hundreds of cycles long, which makes this the
largest single waste of a frame on a mid-range phone.

Measured in the cloud (lavapipe, `examples/ship_harbour`, 1170x540, the sea alone = frame less the frame without it):
with 16x16 cells instead of 128x128 the same pixels cost 41 to 48% less. The waves need the fine grid, so the grid stays
and the repeated shading goes.

A depth prepass doesn't help: the triangles share edges, not depth. What the surface hides of itself (waves behind a
crest) is a smaller, second waste; it goes too.

## What others do

- **Visibility buffer** (Burns and Hunt, JCGT 2013; Nanite, SIGGRAPH 2021 and "Nanite GPU Driven Materials", GDC 2024):
  keep a triangle's number a pixel, fetch and interpolate its three vertices when shading. Forward+ here has one
  ([visibility-buffer.md](visibility-buffer.md)). The sea's vertices aren't in a buffer: `vertex()` reads some ten
  textures for each, so a pixel would run it three times.
- **Deferred attribute interpolation** (Schied and Dachsbacher, HPG 2015): keep the attributes and their derivatives once
  a triangle, in a table. Pays when a triangle covers many pixels; here it covers a few.
- **Deferred shading's own first step**, taken before the material instead of after it: let the rasterizer
  interpolate, and keep what it gives. The G-buffer is then the varyings, not the material. Unreal's Single Layer Water
  ([docs](https://dev.epicgames.com/documentation/unreal-engine/single-layer-water-shading-model-in-unreal-engine))
  likewise treats water as one layer, shaded in a pass of its own.
- **Hardware**: Arm's fragment prepass (Immortalis-G925, 2024) and Adreno's LRZ remove hidden pixels, not repeated blocks,
  and small triangles make that removal weaker too (Arm, Mobile Best Practices, Vulkanised 2025).

The third is built: no vertex work a pixel, no table, and the sea has 13 channels of varyings.

## How it works

1. **Keep Varyings.** The surface is drawn with its own `vertex()` into up to four textures and a depth buffer of its own
   (cleared, never stored). The fragment stage runs `fragment()` for its `discard`s only; the driver's compiler drops
   everything else (Arm's compiler on Mali-G68: 1.4 cycles for the sea). The nearest layer stays.
   - Target 0: depth (32-bit float), negative on back faces, 0 where there is nothing. A varying channel that would need
     a target for itself goes beside it.
   - Then the varyings, four channels a target: `mediump` and `lowp` ones as 16-bit floats, the rest as 32-bit.
   - The sea: RG32F, RGBA32F and two RGBA16F, 40 bytes a pixel.
2. **Shade.** At the surface's place in the back-to-front list, one triangle: a pixel with nothing kept, or behind the
   scene's depth, is discarded after two texture reads. The rest get their varyings, `VERTEX` from the depth, `FRONT_FACING`
   and `FRAGCOORD`, and run the same code, with the same lights, fog and blending. `dFdx()` and its kin work across the
   pixels of the one triangle.

No shader version is added: the material's lightmap version, which such a surface has no use for, does step 1, and a
specialization constant of the colour version does step 2. The material needs a depth texture; the renderer copies one
for it.

It draws as usual, with the same shader, where it can't: 3D MSAA, two eyes, a reflection probe, debug views, a MultiMesh,
varyings that are integers, `flat`, matrices or arrays, more than four targets, or shaders with `depth_draw_always`,
stencil, points or their own `DEPTH`. One surface a view: the one with the most vertices.

`NORMAL` starts as the triangle's own normal: a smoothed one is the material's to pass in a varying, as the sea does.

## At a lower shading rate

Phones with shading rates ([adaptive-vrs.md](adaptive-vrs.md)) shade 43 to 68% of the ship demo's sea in fragments of two or
four pixels, which takes another 26 to 46% off its fragments. A triangle's own edge is still cut a pixel at a time there, but
the surface's edge is now inside one large triangle, and a `discard` drops or keeps the whole fragment. On six stills of the
demo (1170x540) that put 300 to 1,000 pixels of the outline on the wrong side, up to 98 of 255 apart.

- Every pixel under the fragment is tested against the kept depth and the scene's, and `gl_SampleMask` keeps those that
  pass: with fragments of several pixels its bits are the pixels, the first one the highest
  ([Vulkan, coverage index](https://docs.vulkan.org/spec/latest/chapters/primsrast.html);
  [Direct3D 12, `SV_Coverage`, tier 2](https://github.com/microsoft/DirectX-Specs/blob/master/d3d/VariableRateShading.md)).
- The fragment is shaded with the middle pixel's varyings, or where the surface isn't there, with those of a pixel where it
  is: `FRAGCOORD`, `SCREEN_UV` and `SCENE_DEPTH` are then that pixel's.
- A device that can't take a sample mask at a lower rate (`fragmentShadingRateWithShaderSampleMask`; 881 of 1,010 Android
  reports on gpuinfo.org have it, 29 Dec 2026) shades the surface at full rate by itself.
- At full rate the test is one pixel: 1.3 arithmetic and 1 load cycle more on Mali-G68, under 1% of the sea.

## Picture

Off, a frame is the same to the bit as before. On, two things change:

- Waves behind a crest no longer show through it: before, the sea's triangles blended in the grid's order, and foam from
  behind lay over the water in front in some directions.
- Where two layers meet, the 2x2 block's derivatives span both, so a texture there may read a smaller level for a pixel.
  Not visible at full crop in the ship demo.

## Measured

Cloud (lavapipe, 1170x540, ms of the sea alone, off and on):

| View | Off | On | Saved |
| --- | --- | --- | --- |
| Beside the boat | 194 | 134 | 31% |
| Beach from above | 305 | 188 | 38% |
| From the quay | 97 | 68 | 30% |

The first pass is 11 to 22 ms of that. On a phone it is two trips of 40 bytes a
pixel through memory, about 50 MB for a screen of water.

Phones (29 Dec, ship demo at half width and height, mean of a whole lap in ms, two laps each): **no gain, so it is not
merged.**

| Phone | On: first pass + shading | Off |
| --- | --- | --- |
| Galaxy A35 (Mali-G68) | 38.6 + 136.3 = 174.9, 44.3 + 117.0 = 161.3 | 157.8, 140.2 |
| Galaxy S25 (Adreno 830) | 9.7 + 8.5 = 18.2, 9.5 + 10.2 = 19.6 | 17.2, 17.6 |

A second test (30 Dec) split the first pass. Against passes of fixed work in the same frames, drawing the sea once cost the S25 half
as much again as drawing it the usual way (10.5 + 8.6 ms beside 14.0 and 16.2). The shading alone does fall by nearly half. The first
pass eats it: 1.1 ms with none of its pixels, 6.6 with a quarter, 10.5 with all, so it pays for the pixels, though not in proportion:
small triangles repeat work there too, and each repeat writes up to four targets. The A35 showed no gain either (62 + 174 ms beside
178 and 252; its clock moved).

A coarser grid instead (64x64 cells for 128x128, on lavapipe, today's cheaper sea) saves 0 to 10% and moves 0.3 to 0.8% of the
picture's values by more than 24 of 255.

## Checks

- `docs/bench/shade_once` (`--rendering-method mobile`): ten views and cases, off against on, and the counters
  `shade_once_asked` and `shade_once_drawn` (`RenderingServer.get_perf_feature_counters()`).
- `docs/bench/mobile_vrs --shots=edge`: the outline at lower rates is the outline at full rate, and fragments are cut inside.
  It needs a device with shading rates: `.github/workflows/vrs-warp.yml` runs it on WARP.
  29 Dec: 85% of the sheet's 47,684 pixels shaded coarsely, no pixel of its outline apart from full rate.

## Next, if the phones ask for it

- Read the varyings from tile memory (a subpass input) instead of from textures, so nothing leaves the chip.
- Derive the drawn position from the depth instead of keeping it: 8 bytes less.
- Two eyes: textures with two layers.

Sources: [Burns and Hunt 2013](https://jcgt.org/published/0002/02/04/paper.pdf),
[Schied and Dachsbacher 2015](https://cg.ivd.kit.edu/publications/2015/dais/DAIS.pdf),
[Arm, Mobile Best Practices, Vulkanised 2025](https://www.vulkan.org/user/pages/09.events/vulkanised-2025/T18-Pete-Harris-Arm-MobileBestPractices.pdf),
[Arm, the fragment prepass, 2024](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/immortalis-g925-the-fragment-prepass).
