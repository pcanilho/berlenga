# Mobile renderer: a float color buffer

The Mobile renderer kept its 3D colors in A2B10G10R10, linear, from 0 to 2. Every light brighter than 2 was cut off:
glow around lamps and the sun was much weaker than on Forward+ (18.8 dB between the two in the glow shot of
`docs/bench/mobile_smoke`), AgX had to use a white of 2, and dark gradients had only 1/512 a step.

## What others use

- Unreal's mobile renderer: `PF_FloatR11G11B10` by default, A2B10G10R10 where alpha is needed
  ([Meta's Unreal tonemapping page](https://developers.meta.com/vr/documentation/unreal/unreal-tonemapping/)).
- Unity URP: R11G11B10 for 32-bit HDR, "recommended for mobile", with a warning of blue and yellow banding
  ([HDRColorBufferPrecision](https://docs.unity3d.com/Packages/com.unity.render-pipelines.universal@15.0/api/UnityEngine.Rendering.Universal.HDRColorBufferPrecision.html)).
- Qualcomm: R10G10B10A2 first, R11G11B10 for greater color depth without alpha, RGBA16 last
  ([Adreno best practices](https://docs.qualcomm.com/doc/80-78185-2/topic/mobile_best_practices.html)).
- Android's 2025 Vulkan profile makes B10G11R11 a standard format; before that a device may lack it as a render target.
- Arm compresses framebuffers (AFBC) of B10G11R11 from Valhall on (G57, G77). Mesa's driver says the same:
  no AFBC for it below architecture 9 (`src/panfrost/lib/pan_afbc.h`).

## What is built

- `rendering/viewport/mobile_color_format`: Automatic (default), 10-Bit, Float. Automatic takes B10G11R11 where it can be
  drawn to, except on Mali before Valhall, where the lost compression would cost bandwidth.
- The same 32 bits a pixel, so the counted memory traffic stays the same.
- 10 bits stay for what needs alpha or holds display-encoded colors: transparent viewports, and the images between tonemap,
  SMAA and the spatial upscalers.
- The sky's radiance map and the reflection probes hold light and need no alpha, so they take the same format
  (`_render_buffers_get_map_color_format()`), as Unity's probes do. Their downsampling and filtering round to the nearest in
  the shader: a GPU may round down, and each level is made from the one before.
- What a sky shader draws at half or quarter resolution is RGBA16F with either setting. Its alpha is the opacity of clouds,
  and two bits gave it four steps.
- Rounding with noise in the scene and sky shaders (`float_color_dither_inc.glsl`). The format has 64 steps between two
  powers of two for red and green and 32 for blue (Bart Wronski,
  [Small float formats](https://bartwronski.com/2017/04/02/small-float-formats-r11g11b10f-precision/)), which shows as
  bands and hue shifts in bright skies. The shader rounds itself, so a GPU's own rounding makes no difference.
- AgX uses the Environment's own white with the float format, as on Forward+.

## Checked (24 Dec, lavapipe)

- `mobile_smoke` against Forward+: glow 30.4 dB (18.8 with 10 bits), the other shots as before (38.9 to 47.7).
- Traffic counted with `RD_PASS_CENSUS=8` at 1600x720: 5.90 MB read and 33.62 written in the lit shot, with either format.
- Dynamic resolution at 0.75 against the full size: glow 33.1 dB, lens flare 34.9 (28.6 with 10 bits). Against buffers of
  0.75 of the size the two are further apart than with 10 bits (32.3 and 28.7), since those buffers' own glow and flare
  are wider.

- `docs/bench/sky_light` against Forward+, on lavapipe:

| Shot | Before | Float maps |
|---|---|---|
| A sky picture with a sun of 2,000 | 22.8 dB | 48.9 dB |
| The same through a camera with an exposure | 19.5 | 49.4 |
| A room of bright lamps seen by a reflection probe | 11.8 | 42.6 |
| A sky layer's alpha as a ramp | 22.0 | 54.1 |
| Fog that takes its color from the sky | 24.0 | 46.4 |
| Clear coat | 30.4 | 42.5 |
| Rough gold under a sun | 30.6 | 41.3 |

The last three were faults of their own: fog, clear coat and the ambient light of probes left out the factor of 2 of the
10-bit maps, and rough metal had no compensation for light that bounces twice between microfacets
([Filament, 4.7.2](https://google.github.io/filament/Filament.html#listing_energycompensationimpl)). They are fixed for the
10-bit setting too.

## Open

- Many thin transparent layers drift toward yellow: every blend is rounded in the target, and blue has the coarsest steps.
  Measured on lavapipe: 30 grey layers at alpha 0.03 give sRGB 167, 167, 158 (Forward+ 174, 10 bits 172); 60 faint additive
  layers give a blue of 99 instead of 121. Noise scaled by 1 / alpha helped little and made another case worse. A phone's
  blending may round to the nearest and lose less, so it is on the phone list.
- Time on a phone: Adreno names the 10-bit format as the one its hardware is tuned for.
