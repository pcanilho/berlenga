# Phones under heat: thermal state, dynamic resolution on Mobile, a spatial upscaler, phone quality rows

Issue #610. A phone keeps its clocks for a few minutes, then the SoC throttles as the skin warms; a game that renders
the same work all the time drops frames after that. The Mobile renderer had no way to shed work while it runs: dynamic
resolution was Forward+ only (`set_dynamic_render_size_blocked(true)` in `render_forward_mobile.cpp`), FSR 1 fell
back to bilinear, the engine read no thermal state, and the quality ladder had no phone values. Everything here is off
by default; Forward+ is unchanged.

## Sources, newest first

- **Android Dynamic Performance Framework, Thermal API** (Android developers, page updated 2025; NDK reference read
  22 Dec 2026). `AThermal_getCurrentThermalStatus` and the status listener (API 30), `AThermal_getThermalHeadroom`
  (API 31: 0 = no throttling, 1.0 = `SEVERE`; NaN when unsupported or polled more than about once a second; a
  forecast of N seconds), `AThermal_getThermalHeadroomThresholds` (OEM headroom per status) and a headroom listener
  (API 36, Android 16). Guidance: headroom 0.85 may be `LIGHT`, 0.95 `MODERATE`, above 1.0 `SEVERE`: reduce work at
  once and keep it lower until headroom drops; if the status stays `NONE` while headroom is 0.85 or more, trust the
  headroom. After overheating, drop below the sustainable level, then step back up.
- **Netmarble, Game of Thrones: Legends (ADPF case study, Mar 2025)**: resolution is the main lever ("the most
  significant impact on GPU load and thermal output"), then the target frame rate, lowered gradually from 60 to a
  floor of 30 and raised gradually back; shadows and textures were left alone (small thermal effect). Mean headroom
  1.04 -> 0.92, frame rate held at 50-60 instead of 40-56.
- **Arm SteelArms on Unreal (ADPF story, Nov 2024)**: the Thermal API drives Unreal's scalability groups down as the
  device starts to throttle, gradually, staying under 1.0 headroom.
- **Unity Adaptive Performance 5 / Android provider**: scalers (resolution, frame rate, LOD, others) with min/max
  scale, moved by the thermal warning level and trend; ADPF performance hints each frame.
- **Apple `ProcessInfo.thermalState`** (nominal, fair, serious, critical; `thermalStateDidChangeNotification`);
  Apple's energy guide: at serious and above reduce frame rate and work.
- **Snapdragon Game Super Resolution 1** (Qualcomm, BSD-3-Clause, v1 2023, edge direction 2025): one fragment pass,
  12-tap Lanczos-like filter plus adaptive sharpening, ~0.3-0.5 ms from 1240x576 on SD888-8Gen2; edge threshold 8/255
  for phones, sharpness 1-2. GSR 2 (2024) and Arm Accuracy Super Resolution (2024, MIT, from FSR 2.2) are temporal:
  they need motion vectors and history, which the Mobile renderer does not keep outside XR; left for later.
- **AMD FSR 1** (EASU + RCAS): `FsrEasuCon` takes the input viewport and the input texture size separately, made for
  dynamic resolution inside a larger texture. Presets: 0.77 / 0.67 / 0.59 / 0.5 per axis.
- **Headsets**: Meta Quest dynamic resolution scales the viewport inside a swapchain of the largest size
  ([Meta, Unreal guide](https://developers.meta.com/horizon/documentation/unreal/dynamic-resolution-unreal/)); Unity's
  OpenXR 1.17 does the same from the runtime's recommended size
  ([manual](https://docs.unity3d.com/Packages/com.unity.xr.openxr@1.17/manual/features/automaticdynamicresolution.html)).
- **Custom passes**: HDRP rescales the viewport and gives passes the scale
  ([HDRP 17.2, Dynamic Resolution](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.2/manual/Dynamic-Resolution.html));
  a depth of field that mixed full and scaled pixels in Unreal 5.7
  ([forum report](https://forums.unrealengine.com/t/dof-coc-radius-unit-mismatch-produces-pixelated-bloom-like-artifacts-at-low-screen-percentage/2763903)).
- Background: Binks, "Dynamic Resolution Rendering" (Intel, GDC 2011); the fork's own controller after Unreal's
  heuristic (docs/ideas/dynamic-resolution.md).

## Design

1. **Thermal state on `OS`**: `get_thermal_state()` (unknown, nominal, fair, serious, critical) and
   `get_thermal_headroom(forecast_seconds)` (-1 where the platform gives none), signal `thermal_state_changed`.
   Android: the NDK functions loaded from `libandroid.so` at run time (the export's minimum SDK stays), status from
   the listener, headroom polled at most once a second and cached. Android's seven statuses map to Apple's four:
   none -> nominal, light and moderate -> fair (no significant impact), severe -> serious, critical and above ->
   critical. Apple (iOS, visionOS, macOS): `NSProcessInfo.thermalState`. Other platforms: unknown. Tests:
   `BERLENGA_THERMAL_FORCE="state[:headroom]@seconds,..."`.
2. **Thermal controller** (`RenderingQuality`, `rendering/quality/thermal/enabled`, off): a step from the state and
   the 10 s headroom forecast, the larger of the two. Fair or headroom 0.85: step 1; serious or 0.95: step 2; headroom
   1.0: step 3; critical: step 4. Netmarble's order: steps 1 and 2 cap dynamic resolution's largest scale
   (`thermal/fair_max_scale` 0.85, `thermal/serious_max_scale` 0.7); steps 3 and 4 lower the frame rate cap to 0.75
   and 0.5 of the target (never under `thermal/min_fps`, 30), and dynamic resolution's budget follows the cap.
   `thermal/quality_drop` (off) also lowers the quality ladder one level at step 3 and above, without saving it as
   the player's choice. A higher step applies at once; the step comes back down one at a time, after the lower step
   held for `thermal/recover_seconds` (30). Log line `THERMAL step a -> b`.
3. **Dynamic resolution on Mobile** under a spatial upscaler that reads a part of its input (FSR 1, GSR 1): the
   render buffers stay at the internal size; opaque, sky and transparent draws take the render size's part as their
   region, and the scene data's screen size is the render size, so the frame is the one a buffer of that size would
   give. The tonemap draws only that part (render area) and the upscaler reads it. Held at the internal size (log
   line as Forward+): compositor effects that don't declare support, a headset's own shading rates, motion vectors, a depth override outside a
   headset, a canvas background, debug draws. The rest works on the part ("Whole-frame features on a part" and "The last
   holds" below). With dynamic resolution on,
   a spatial mode is kept at scale 1 and the upscaler is skipped while the render size is the output size.
   **Whole-frame features on a part** (23 Dec, after the correctness pass: with glow, MSAA or water in the scene the
   setting did nothing). MSAA resolves the render area. Screen, depth and AO textures hold the part in their top
   left; `multiview_uv()` scales the view's UV by the part's share and keeps it half a texel inside, as on Forward+
   (Binks' viewport in a larger target), and each mip of the screen copy draws one texel past the part, holding its
   edge, for filtered lookups. SSAO already ran on the part but was read as if it covered the buffer. Glow's first
   pass spreads the part over the whole blur chain, so the glow keeps its size on screen while the scale moves and
   the later passes stay as they were; the tonemap reads glow and glow map at the view's UV. FXAA's taps stop at the
   part's edge. SDFGI needed nothing: its probes are read in world space.
   **The last holds** (24 Dec). *SMAA*: its three passes draw the part, and lookups stop at the part's last texel
   centre, where a buffer of that size would clamp. *Depth of field*: the same, and the blur's reach, set in pixels of
   the internal size, is scaled by the part's share, so the bokeh keeps its size on screen. (Unreal 5.7 mixed the two
   units at low screen percentages: blocky, oversized blur.) *Compositor effects*: a custom pass can't be mapped from
   outside, so it says so itself, as Unity's custom passes take the RTHandle scale and Unreal's take a view rect:
   `CompositorEffect.supports_dynamic_resolution` (off, and the frame is held), with
   `RenderSceneBuffersRD.get_render_size()` for the part. The engine's own (lens dirt, lens flare, light shafts, fluid
   surface, gas) follow it. *VR*: the uniform and region changes are per view already; the scene shader's
   `multiview_uv()` and the tonemap's FXAA and glow lookups now scale per view too. Through FSR 1 or GSR 1 each view's
   part is upscaled into its layer. With no upscaler, the usual headset set-up, each view is drawn into the top left of
   the headset's image and the runtime is told to show that part (`XRInterface::set_drawn_region`; in OpenXR the
   projection view's `imageRect`, and its depth layer's), as Meta's and Unity's dynamic resolution do: no extra pass, and
   the compositor's own filter does the scaling. Foveated rendering uses a VRS texture here and still holds.
   *Leftover memory*: a linear tap on the part's last texel centre still reads the texel past it, at weight zero, and
   zero times a NaN is a NaN. New buffers hold recycled memory, so each blur pass pulled it one texel further in: a black
   strip beside light shafts, and with HDR 2D any pass could show it. Scene buffers and the effects' own targets are
   now cleared once, the first time they are used (`TextureFormat::clear_on_first_use`, the path Direct3D 12 already
   needed); drawn texels past a shrunk part are finite, so nothing is cleared per frame.
4. **Upscalers on Mobile**: FSR 1 runs on Mobile (its compute pass writes the render target, which already has
   storage use). GSR 1 is a new mode (`VIEWPORT_SCALING_3D_MODE_GSR`), one fragment pass into the render target, so
   it suits tilers; any Vulkan, Metal or D3D12 device. Inside a part, both read the 2x2 gathers they always read;
   footprints that cross the part's edge read clamped texels, so a part upscales exactly as a buffer of that size.
   Which one is cheaper is a device question (GSR is tuned for Adreno; one pass against FSR's two): timing waits for
   Paulo's phones.
5. **Phone rows**: rows that apply only under the Mobile renderer, over the general ones, from shipped values:
   texture budget for 4-6 GB phones (Low 512 MB, Medium 1024 MB), sun shadow atlas (Low 1024), Mobile fog grid
   (Low 32, Ultra 64) and the Mobile SDFGI cascade size (Ultra 128). High keeps the project's values.
6. **Fog fallback**: the Mobile froxel fog checks at startup that the device can make its storage volumes
   (`R16G16B16A16_SFLOAT` 3D storage, sampling and copies) and stays off with one warning if not.

## Proof

Lavapipe, Mobile renderer, 400x225 test scene (sky, sun shadows, textured ground, 24 shapes), 22 Dec 2026:

- **Part = native.** A forced 0.8 render size (`BERLENGA_DYNRES_FORCE=0.8`, scale 1) against a native 0.8 scale,
  same upscaler: GSR and FSR both differ by at most 1/255, once the native run's texture mip bias is matched. Without
  that match only the textured ground differs (at most 33/255): a native scale lowers the mip bias by `log2(scale)`,
  while dynamic resolution keeps scale 1's bias, as it already does under DLSS on Forward+.
- **Whole-frame features (23 Dec).** `docs/bench/mobile_smoke --part=0.75` against `--native=0.75`, 400x224: MSAA
  44.0 dB, SSAO 44.0, screen and depth reads 42.4, FXAA 46.3, SDFGI 44.1, glow on a dark scene 40.9 (and 32.1 against
  the full size, where the native scale gives 31.8: its glow is wider). What differs is the decal's mip bias. At the
  full size all stills are byte-identical to the build before. The precheck runs the pair.
- **SMAA, depth of field, effects (24 Dec).** Same pair: SMAA 42.7 dB, depth of field 48.6 at Low (48.1 with MSAA), a
  custom effect that reads color and depth 43.9. `docs/bench/dynres_effects`: light shafts 96.4, lens dirt 49.5, gas
  102, gas under shafts 70, fluid 39.3 (39.2 from run to run); the flare 32.9, because its blur works in quarters of the
  full size: the part is nearer the full-size picture (28.6) than the small buffer is (27.1).
- **VR (24 Dec).** `docs/bench/xr_smoke --part=0.75` against views of that size, no upscaler: byte-identical without
  glow, SMAA 62.5, SSAO and fog 53, glow 87, glass 87.6, depth of field 87.7. Through GSR 1: 51 to 95.
- **Leftover memory (24 Dec).** Every new scene buffer filled with NaN in place of the clear, a 0.75 part, HDR 2D: all
  of MSAA, FXAA, SMAA, depth of field, effect, glow and screen reads changed (11.6 to 56.7 dB). Mobile's default 10-bit
  color can't hold a NaN and did not change. With the clear, repeat runs are byte-identical.
- **Thermal steps.** `BERLENGA_THERMAL_FORCE="nominal@0,serious@12,nominal@15"` with `BERLENGA_DYNRES_LOG=1`: step 0
  to 2, scale 1.0 to 0.7 at once ("thermal ceiling"), then 0.85 and 1.0 one step per `recover_seconds`. A critical
  state caps `Engine.max_fps` at half the target and puts the project's value back on recovery.
- **Off.** With the settings at their defaults no new path runs: the thermal steps return before reading the OS, the
  Mobile hold keeps dynamic resolution off unless the setting is on, and an empty tonemap region draws as before.
  FSR 1 picked on the Mobile renderer now runs FSR 1 instead of falling back to bilinear.
- Device timing (30 minutes on one Android and one iOS phone, steps logged) needs Paulo's phones.
