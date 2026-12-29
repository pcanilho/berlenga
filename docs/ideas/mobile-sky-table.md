# The weather sky on phones: the air as a table

Issue 1203. On a Galaxy S25 the weather sky over the whole screen (1080x2340) took 0.6 to 1.6 s a frame, on a Galaxy A35
1.5 to 3 s; without clouds still 0.56 and 1.5 s. So the air was the first thing to fix: every pixel of its quarter
resolution pass (158,000) marched 88 steps each frame, 56 of them with the clouds' shadow, which without a shadow map is a
march of its own.

## What others do

- Hillaire, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique" (EGSR 2020): the sky's light by
  direction in a small latitude and longitude table, texels crowded at the horizon. The method was measured on an
  iPhone 6s.
- Unreal Engine's documentation (read December 2026) still uses it (`r.SkyAtmosphere.FastSkyLUT`), on Mobile too, and
  advises 256 x 256 texels as a start where clouds cast shadows in the air.
- Unreal's real-time sky capture is drawn in slices over several frames.

## What is built

- A sky shader that reads `QUARTER_RES_TABLE` has its quarter resolution pass drawn into a table on the Mobile renderer
  (`rendering/environment/sky/mobile/quarter_res_table`), a band of rows a frame. The shader chooses the direction of each
  texel and reads the table with `quarter_res_table(uv)`. 384 x 192 texels over 32 frames are 2,304 a frame.
  The clouds' shadow map has texels of 160 m; 384 texels round the horizon are that size at 10 km.
- `WeatherSkyMaterial` lays it out as `WeatherMap3D`'s sky-view table (`atmo_view_table_uv()`), with the clouds' shadow in
  it, so it needs neither a `SkyClock` nor a `WeatherMap3D`. The mean sky light over a cloud, the same for every pixel, is
  in the first row's alpha. The Milky Way is finer than the table and is drawn with the stars.
- The air in front of the clouds takes 8 shadowed steps in place of 48, placed anew each time a pixel is drawn again.
- The clouds are accumulated at half the screen's resolution on Mobile (`reprojection_resolution.mobile`).
- `WeatherMap3D` with an empty `sun_light` bakes the clouds' shadow in the air and the light grid from the sky's own sun.
  Before, such a scene marched the clouds for each of the air's steps. This holds in all renderers.

`sky_table_texels` in `RenderingServer.get_perf_feature_counters()` counts what the table drew in the last frame.

## Limits

- Not with several views (XR). A sky with the table has no compute passes, on any GPU: the choice is part of the shader's
  key, and an export bakes shaders for another GPU than the editor's.
- A sudden change of the light (a cut from noon to night) fills the table in 4 frames; a clock's steady turn follows in
  32. The clouds take 64.

## Measured, 28 December

Galaxy S25, 1080x2340, `phone_clouds` (GPU ms a frame): `WeatherMap3D` without clouds 474 before, 3.6 now; with its clouds
switched on 1,517 before, 32 now (table 1.4, clouds 10 to 13, their accumulation 1.5, reflections 7 to 10). No cloud
stands in that scene's view, on the desktop neither, so a sky full of clouds is not measured yet. Drawing the whole table
in the first frame takes about half a second there without a `WeatherMap3D`.

Pictures (`docs/bench/sky_table`, lavapipe, weather held still), for day, into the sun and low sun:

- the table against none, clouds at full resolution in both: 47.6, 40.9 and 47.6 dB
- the engine before this against this one without the table: 64.6, 44.3 and 50.6 dB
- clouds at half resolution against full, both with the table: 40.8, 40.3 and 39.9 dB. Thin wisps and the clouds' edges are
  visibly softer.

## Measured, 29 December

`phone_sky_view`, a sky full of clouds, 1080x2340, GPU ms a frame:

| | Galaxy S25 | Galaxy A35 |
| --- | --- | --- |
| no clouds | 11.6 | 55.9 |
| clouds at half size (the phones' default) | 49.2 | 142 |
| clouds at full size | 137 | 533 |
| the march alone, half / full | 41.6 / 125 | 99.6 / 413 |

The S25 draws the clouds too smooth, with small holes 64 pixels apart; the A35 agrees with the desktop. `clouds.md` ("The kinds of
cloud a phone's sky lacks") has what makes the march shorter.
