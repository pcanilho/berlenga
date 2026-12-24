# Dynamic resolution (16 Dec 2026)

Hold a frame-rate target by changing the render size frame to frame under the temporal upscaler, inside buffers
allocated once at the largest size. Paulo picked it on 16 Dec (card "All three", thread "Find performance techniques
we're missing"); it is the one standard tool every engine below ships that the fork lacked
(missing-techniques-dec2026.md, item 1). Opt-in: off unless a target is set; settled frames under the budget render
at the user's scale exactly as today.

## Sources, newest first

- **Unreal Engine 5.x, "Dynamic Resolution"** (Epic docs, read 16 Dec 2026). A heuristic sets the *primary* screen
  percentage from the previous frames' GPU time: `r.DynamicRes.FrameTimeBudget`, `TargetedGPUHeadRoomPercentage`
  (budget share kept free), `HistorySize` (frames averaged: short is noisy, long lags), `ChangePercentageThreshold`
  (no resize below it), `MinResolutionChangePeriod` (frames between changes: noise, temporal jitter, anti-aliasing
  divergence), `MaxConsecutiveOverbudgetGPUFrameCount` (panic: drop at once and reset the history), Min/Max screen
  percentage 50/100, `CPUBoundScreenPercentage`. Render targets are sized for the upper bound; GPU pixel cost is taken
  as proportional to the screen percentage squared. The secondary (upscale) percentage never changes: the temporal
  history keeps the output size. PC DX12 and Vulkan supported; operation mode off by default.
- **DOOM: The Dark Ages (id Tech 8, 2025)**, PC settings: "Resolution Scaling Mode: Dynamic" with "Resolution Scaling
  Target FPS" 60 by default; path tracing update keeps it.
- **NVIDIA DLSS Programming Guide 310.5.0** (Dec 2025), section 3.2.2: the optimal-settings query returns min and max
  render sizes per mode, inclusive; each evaluate may pass `InRenderSubrectDimensions` (with a subrect base), which
  "can vary from frame to frame"; only an output-size change needs re-creation; update the texture mip bias with the
  render size; keep the render aspect ratio. Streamline's `DLSSOptimalSettings` and `DLSSDOptimalSettings` (Ray
  Reconstruction) carry the same `renderWidthMin/Max` (fork: thirdparty/streamline/include/sl_dlss.h, sl_dlss_d.h);
  Streamline takes the subrect as the `sl::Extent` of each tagged resource.
- Background: Binks, "Dynamic Resolution Rendering" (Intel, GDC 2011), the max-size buffer + viewport technique;
  every console generation since.

## Design here

1. **Buffers stay at the user's size.** `RenderSceneBuffersRD` keeps `internal_size` (from `scaling_3d_scale`, as
   today) and gains a per-frame `render_size` <= `internal_size`, same aspect. Nothing is reallocated when it moves,
   so no history is lost and no uniform set is rebuilt.
2. **Controller** (RendererViewport, per viewport), Unreal's heuristic with its defaults where they exist:
   GPU time of the viewport from its timestamps (the measured render time, turned on while dynamic resolution is);
   budget = 1000 / target fps x (1 - headroom 5%); mean of the last 16 frames; pixel cost proportional to area, so
   the new scale = old x sqrt(budget / mean); clamp to [min_scale, 1] of the user's size and to DLSS's min/max for the
   current mode; apply only past a 2% change and 8 frames after the last change; 3 frames over budget by more than
   10% drop at once (panic) and restart the history. Upscaler off: dynamic resolution stays off (nothing would
   restore the output size).
3. **Consumers read `render_size`, not `internal_size`,** for dispatch sizes, viewports and pixel/UV mapping; textures
   keep their full size. A pixel's UV in a buffer is `pixel / render_size` for projection, `pixel / internal_size`
   for sampling. Reprojection to the previous frame uses the previous frame's render size (kept beside it).
4. **Upscaler**: DLSS SR and RR get the subrect (`sl::Extent{0, 0, w, h}`) on every input tag, the mip bias follows
   `log2(render / output)`, the jitter phase count follows the render size. Output size unchanged.
5. **Settings** (project, viewport): `rendering/scaling_3d/dynamic_resolution` (off), `dynamic_resolution_target_fps`
   (60), `dynamic_resolution_min_scale` (0.5 of the user's scale, Unreal's 50%). Bench flag `--dynres=FPS[,MIN]`.
   Log line `DYNRES scale=... gpu_ms=...` each change.

## Phases

1. Path-traced product path: trace launch (RT_LAUNCH_SIZE already abstracts the launch), ReSTIR and the radiance
   cache's pixel buffers, sky after trace, the depth copy, transparency on top, volumetric fog pixel pass, DLSS RR.
2. Raster path: framebuffer viewports, screen-space effects (SSAO, SSIL, SSR, fog), TAA/DLSS SR. Larger: every
   effect reconstructs positions from a UV that assumes the full buffer (Unreal's ScreenPositionScaleBias problem).
3. PC: meadow PT with a 60 target vs fixed scale (frame times, 100% crops at the floor), valley spikes.

## Proof

Cloud (lavapipe, no DLSS): render_size forced to a fixed fraction must give the same image as a buffer of that size
(byte-identical before the upscaler), and the controller's response logged on a synthetic GPU time. 4090: frame time
held at the target on the meadow and valley, crops at 100% at the floor scale against the fixed scale.

## Built, phase 1 (16 Dec)

- **Controller**: `RendererViewport::_update_dynamic_resolution()`, called before each 3D render. Viewport GPU time from
  its `vp_begin`/`vp_end` timestamps (taken while dynamic resolution is active), Unreal's heuristic above. Floor: the
  setting's `dynamic_resolution_min_scale` and DLSS's own minimum for the mode in use
  (`StreamlineContext::dlss_min_render_size()`, Ray Reconstruction's settings on the traced path). Log line
  `DYNRES scale a -> b gpu_ms .. budget ..` with `BERLENGA_DYNRES_LOG=1` or `--verbose`. Settings
  `rendering/scaling_3d/dynamic_resolution` (off), `_target_fps` (60), `_min_scale` (0.5), `_headroom` (0.05).
- **Only under DLSS**: the input subrect is DLSS's (`sl::Extent` on every input tag). Other upscalers keep the full size.
- **Buffers**: `RenderSceneBuffersRD::render_size` / `prev_render_size`, set once a frame; textures stay at the
  internal size and are never reallocated for it.
- **Trace**: launched at the render size. `RTLaunchBand` grows two words (`reuse_grid`, `prev_size`). The reservoirs
  that outlive the frame (light reuse, indirect reuse: reservoirs, records, pair visibility) are laid out on the
  internal size's grid (`rt_reuse_grid()`, `rt_reuse_index()`), so last frame's are where they were after a size
  change; reprojection goes through `rt_prev_pixel()` (same UV at last frame's size) and `rt_prev_inside()`. With the
  render size equal to the internal size every index and reprojection is the one before (exact branch). Per-frame
  buffers (path queue, ORCA map, caustics) take the launch size as before.
- **Texture levels**: the RT scene data keeps the internal size, so the ray cones' pixel and the samplers' bias stay
  those of the internal size; together they land on the output's level, which is what DLSS's mip bias
  `log2(render / display)` is for. Nothing is re-created per change.
- **After the trace**, all in the render size's part: the sky before and after the trace (draw list region), the sky
  mask and the depth copy (`copy_r32f_to_depth_fb()` with a source UV section), the sky composite and the output copy
  (dispatch at the render size), the fog volumes' per-pixel march (`VolumetricFogSettings::render_size`), the raster
  transparent pass (region, `frag_coord_scale` = internal / render so the clusters built at the internal size still
  match), the transparency layer composite (`layer_uv_scale`), the traced depth brought to the output size (UV
  section), exposure metering and the local exposure grid.
- **Held at the full size** (the frame is given the internal size at once, the controller waits):
  `RenderSceneBuffersRD::set_dynamic_render_size_blocked()`, set by the traced renderer each frame when it uses
  transparent shaders that read the screen or depth texture, any compositor effect, MSAA, several views, depth of
  field, or depth reconstruction. Each needs a UV mapping of its own (phase 2).
- **Tests**: `BERLENGA_DYNRES_FORCE="0.8[,0.6...][@frames]"` forces a schedule of scales (32 frames each by default)
  whatever the upscaler and timings, so lavapipe can check the path (the output shows the render size's part in its
  top left when no upscaler runs).

## Phase 2 plan, raster path (started 16 Dec)

Same principle as phase 1 and as Unreal's `View.ViewRect` inside `BufferSizeAndInvViewSize`: nothing reallocates when
the render size moves; every pass gets the render size for its dispatch or draw region and a UV scale for reading.

1. **Scene shader**: opaque, prepass and transparent draws take the render rect as their region (as phase 1's
   transparents) and `frag_coord_scale` = internal / render, so the clusters (built once at the internal size) and
   `SCREEN_UV` (then the view's 0..1) stay right. New `scene_data.buffer_uv_scale` (render / internal): every read of
   a screen-space buffer by screen UV (SSAO, SSIL, SSR and its mip level, screen and depth textures, the GI buffers)
   multiplies by it, clamped half a texel inside the rendered part. The shader compiler's `hint_screen_texture` and
   `hint_depth_texture` reads go through the same scale, so user shaders need no change.
2. **Screen-space effects** (`ss_effects.cpp`: SSAO, SSIL, SSR, Hi-Z downsample, screen-space shadows): buffers keep
   `full_screen_size`; each dispatch takes the render size (and its half / quarter for the downsampled passes) as its
   extent; their temporal parts reproject with last frame's size (phase 1's `rt_prev_pixel()` rule).
3. **TAA and FSR2 / DLSS SR**: DLSS SR takes the subrect already (phase 1's `sl::Extent` covers SR's tags too); TAA
   and FSR2 get the render size as input size and the UV scale for their history fetch; FSR2's `renderSize` per
   dispatch (its API allows it below the context's max).
4. **Motion vectors and velocity**: written in UV, unaffected; the velocity copy and decode at the render size.
5. **Fog, sky, volumetric fog**: froxels are UV-based (unchanged); the per-pixel march and the sky draw take the
   region (phase 1 did it for the traced path).
6. **Holds lifted** as each lands: screen/depth texture readers (item 1), MSAA (resolve at the render size), DOF and
   depth reconstruction (UV scale), compositor effects last (they get `render_size` through `RenderSceneBuffersRD`
   and a note in their docs; held while the effect does not declare support): built 24 Dec, as
   `CompositorEffect.supports_dynamic_resolution` (docs/ideas/mobile-thermal-scaling.md).
7. **Proof**, as phase 1: forced 0.8 inside the buffers against a native render of that size, per effect on and off
   (SSAO, SSIL, SSR, TAA, fog, screen texture refraction), byte-identical with the setting off.

## Built, phase 2 (16 Dec, PR 581)

The Forward+ raster view now takes the render size under DLSS (the controller no longer asks for a path traced
view). Commits on PR 581: 2b4f046b (SSAO, SSIL, SSR), db47950f (draws, GPU culling, Bend shadows, fog, VIEWPORT_SIZE),
a42c43fd (subsurface scattering, specular merge), 23544406 (screen, depth, normal-roughness reads), c953f2df (DOF
under DLSS), 34eb839d (two-layer refraction).

- **Region**: after the render lists are filled, `_dynamic_render_size_hold()` decides; otherwise the frame sets
  `render_region` = the render size at the origin, `buffer_uv_scale` and `frag_coord_scale`, and sets the prepass UBO
  up again. `_region_is_rendered_part()` tells the GPU-driven passes that this region is the whole frame.
- **GPU culling kept**: the depth pyramid is built from the drawn depth (its texture still sized from the internal
  size; texels past the part hold 0, nothing occludes there), `screen_texels` = part / 2, two-phase culling compares
  the buffers' size (`DepthPyramid::internal_size`); mesh-shader occlusion scales `viewport_size` by this and last
  frame's `buffer_uv_scale` (the previous-frame UBO now carries last frame's); visibility resolve rects and NDC follow
  the part.
- **Software rasterizer** (PR 564, landed after phase 2): seed, raster, emit and normal-roughness resolve cover the
  part (rows of the part's width in the internal-size buffer; the emit and resolve draws take the part as region), its
  small-triangle split measures pixels at the render height; the visibility stats count the part. Lavapipe, 54 dense
  spheres, every eligible cluster in software, forced 0.8: software = hardware within 1/255 (7 px); off byte-identical
  to main 8980cc9c. Mesh LOD follows the output size, as without dynamic resolution (Unreal biases Nanite's LOD to the
  output the same way), so a forced frame and a native frame of the part's size pick different LODs: compare with
  `mesh_lod/lod_change/threshold_pixels=0` (then max 7/255, soft shadow noise rotated by the scaled fragment position).
- **Ray-traced GI tier** (22 Dec): the gather launches over the part's blocks (the launch band's word 8 carries the
  part's size, 0 without dynamic resolution), the denoise and resolve cover the part, and the block images keep the
  buffers' size with the reflection half at the buffers' block rows, so a render size change keeps each block's
  history in place: the temporal passes read last frame's history at last frame's part (prev_full_size,
  prev_block_size). Lavapipe rt_gi tier shot, forced 0.8: identical to native; off identical to main.
- **SDFGI and VoxelGI** (22 Dec): the screen-space GI pass covers the part (screen size, projection info and dispatch
  from the render size); the colour pass reads the GI buffers at the part's UVs. Half-resolution GI still holds (the
  half-size part ends half a full-size texel from the colour pass's clamp). Lavapipe rt_gi room with SDFGI, forced
  0.8: max 1/255.
- **Screen-space effects' edges** (22 Dec): past the part the SSAO/SSIL gather, blur, interleave and importance passes
  read what their samplers read past the texture's edge (the gather and smart/wide blurs mirror, nearest; the rest
  clamp), through `part_uv_max` in each pass's push constant (2 without dynamic resolution); before, the blurs read
  texels left from a larger frame along the part's right and bottom edges (max 12/255 in the rt_gi room). Now max
  4/255 at an even internal size, 6 at an odd one.
- **Screen-space effects**: SSAO/SSIL gather, importance, blur and interleave over the part's deinterleaved texels,
  view reconstruction divided by the share, taps clamped to the part; SSIL reprojects into last frame's part; SSR
  downsample, Hi-Z (odd modes from the part's size), march, filter and resolve treat the part as the screen. SSS runs
  over the part with UVs and steps scaled. Bend screen-space shadows and per-pixel fog volumes march the part.
- **Screen reads**: `multiview_uv()` maps every screen, depth and normal-roughness lookup's view UV to the buffers'
  UV (clamped half a texel inside); the screen copy and the peeled copy copy and mip the part only.
- **Still held** (log line `DYNRES held at the internal size: <reason>`): half-resolution SDFGI/VoxelGI, TAA or an
  upscaler other than DLSS, a render target region, MSAA, several views, compositor effects that don't declare support,
  depth reconstruction, DOF without an upscaler. The Mobile renderer has its own list (mobile-thermal-scaling.md).
- **Proof** (lavapipe, forced 0.8 at 400x225 against native 320x180, cold shader caches): async lighting bench (fog,
  SSAO, SSIL, SSR, Bend shadows) max diff 2/255, PSNR 62.6; with SSS on every material max 2; with a rough refracting
  slab max 6 (coarse screen mips); refraction_peel at mip 0 max 1. Off is byte-identical to e0672bab in each. Screen
  mips of a part round down per axis (225 rows -> 112 hold 90 of the part), so mip >= 1 lookups land up to half a
  texel off, the same truncation native odd sizes have. Byte compares need cold shader caches on both sides: with a
  warm cache any edit to the scene shader text (a comment) moves about 6% of pixels by 1 on lavapipe.
- **Another scene** (23 Dec, `docs/bench/raster_switches`, moving, `mesh_lod/lod_change/threshold_pixels=0`, a step from
  0.6 to 0.8 on the way): inside the part the same but for SSAO (52 dB, 84 dB without it). The lamps missed the native
  picture's or the part's last row where the internal size is just past a multiple of the light clusters' 32 pixels
  (225): not dynamic resolution's fault, the cluster builder's own framebuffer was rounded down.
