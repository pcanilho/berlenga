# DLSS frame generation: a project setting, multi frame generation and UI inputs

Research note, 7 Dec 2026, written before the code that follows it. Part of the performance work (60 fps path
traced on the 4090 with no visual loss): every 4090 reference figure in the path tracing gap analysis (Cyberpunk 2077
Overdrive, Indiana Jones and the Great Circle) is quoted with frame generation on.

## What the engine already has

The NVIDIA port this fork follows already integrates Streamline 2.10 DLSS-G, so the gap analysis' "no frame
generation" was wrong:

- `Viewport.frame_generation` (default off) and `RenderingServer.viewport_set_frame_generation`. The DLSS effect
  (`servers/rendering/renderer_rd/effects/dlss.cpp`) calls `slDLSSGSetOptions` with `eOn` on the viewport that
  carries it, and `eOff` when it goes. Only in a game (`StreamlineContext::is_game`), never in the editor.
- Reflex is turned on in low latency mode for as long as frame generation runs (`reflex_set_required_by_dlssg`), and
  frame generation waits for Reflex to be running (it presents magenta frames otherwise). PCL markers and
  `slReflexSleep` every frame are in place (`Streamline::emit_marker`).
- Depth, motion vectors and the common constants (camera matrices, jitter, `reset` on camera cuts) are the ones DLSS
  Super Resolution and Ray Reconstruction already get, so frame generation follows both the raster and the path
  traced frame. It runs only with `Viewport.SCALING_3D_MODE_DLSS` (DLAA at scale 1.0 works too).
- `Streamline.get_frame_generation_state()` (status, frames presented, `numFramesToGenerateMax`, VRAM).
- The grass and landscape benches have `--fg` (docs/ideas/realtime-path-tracing-budget.md, "Measuring").

What it lacks: (1) no project setting, only the per-viewport property; (2) always 2x
(`numFramesToGenerate = 1`), even on GPUs that allow 3x and 4x; (3) no UI inputs: neither the HUD-less colour nor
the UI colour and alpha is tagged, so HUD, subtitles and menus are interpolated with the scene; (4) no latency
figure for benches. This note covers those four.

## Sources (newest first)

- **Streamline DLSS-G programming guide**, version 2.14.16 (NVIDIA-RTX/Streamline, `docs/ProgrammingGuideDLSS_G.md`,
  [GitHub](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_G.md)). Facts used here:
  - Section 5.1, required and optional resources: depth and motion vectors as for DLSS-SR; **HUD-less colour**
    (`kBufferTypeHUDLessColor`), "before any UI/HUD elements are drawn", same colour space and post-processing as
    the backbuffer, same size; **UI colour and alpha** (`kBufferTypeUIColorAndAlpha`), RGB premultiplied by alpha,
    alpha 0 where there is no UI. The composite rule is `final.rgb = ui.rgb + (1 - ui.a) * hudless.rgb`. Alpha
    needs enough precision (not R10G10B10A2). Newer SDKs add `kBufferTypeUIAlpha` (alpha only, preferred) and
    `enableUserInterfaceRecomposition`; neither existed in the 2.10 headers; the 2.14.16 headers bring both (docs/ideas/streamline-2-14.md).
  - Lifecycle: `eValidUntilPresent` for inputs valid at present; per-frame tags (`slSetTagForFrame`).
  - `DLSSGOptions::numFramesToGenerate` (1 = 2x, 3 = 4x), capped by `DLSSGState::numFramesToGenerateMax`
    ("if 1, multi-frame is unsupported"). `eDynamic` (Dynamic Multi Frame Generation) needs
    `bIsDynamicMFGSupported`, driver 595.41+, newer SDK, and is "currently limited to D3D12 only".
  - `DLSSGFlags::eRetainResourcesWhenOff` is "strongly recommended": turning frame generation off keeps its memory.
  - Turn frame generation off during pause, loading, full-screen menus and resizes; `eEnableFullscreenMenuDetection`
    needs the UI colour and alpha buffer. Halve motion blur with frame generation.
  - Reflex is mandatory; pacing is measured with FrameView's `MsBetweenDisplayChange`, not `MsBetweenPresents`.
- **NVIDIA DLSS 4.5** (developer blog, 14 Jan 2026, [link](https://developer.nvidia.com/blog/nvidia-dlss-4-5-delivers-super-resolution-upgrades-and-new-dynamic-multi-frame-generation);
  GeForce news, [link](https://www.nvidia.com/en-us/geforce/news/dlss-4-5-dynamic-multi-frame-gen-6x-2nd-gen-transformer-super-res/)):
  Dynamic Multi Frame Generation changes the multiplier in real time, and a 6x mode, both in the MFG Streamline
  plugin, RTX 50 only. Multi frame generation (3x, 4x) has been RTX 50 only since DLSS 4 (Jan 2025); RTX 40 stays at
  2x. On the 4090 the setting therefore means 2x; "Max" asks for whatever the GPU reports.
- **NVIDIA-RTX/godot issue #16** (22 Oct 2026, [link](https://github.com/NVIDIA-RTX/godot/issues/16)): asks the
  upstream port for exactly this (multiplier from the user, maximum detected at run time, 2x fallback, Dynamic MFG
  on D3D12 only). No answer from NVIDIA yet, so nothing to cherry-pick.
- **AMD FSR Frame Generation 4.0.2** (GPUOpen, 28 Oct 2026, [link](https://gpuopen.com/manuals/fsr_sdk/techniques/frame-interpolation-ml/)):
  the ML frame generation on RX 9000; same inputs (depth, motion, camera vectors), about 2.1 to 2.2 ms per
  generated frame at 1440p to 4K. A second vendor path is out of scope here; the inputs below are shared.
- **NVIDIA DLSS Frame Generation plugin for Unreal Engine**, quick start guide
  ([PDF](https://d29g4g2dyqv443.cloudfront.net/sites/default/files/DLSS_Frame_Generation_Quick_Start_Guide.pdf)), the
  shipped engine integration and the model for the UI inputs here:
  `r.Streamline.TagSceneColorWithoutHUD` (default on) tags the scene colour before the UI;
  `r.Streamline.TagUIColorAlpha` (default on) builds the UI colour and alpha from the backbuffer after the UI by
  its alpha channel, with `r.Streamline.ClearSceneColorAlpha` (default on) clearing the scene's alpha after
  post-processing so that only the UI writes alpha. `r.Streamline.DLSSG.Enable` defaults to 0 (off). Reflex is
  switched on automatically when frame generation needs it (`t.Streamline.Reflex.Auto`).
- **NVIDIA, "Understanding and Measuring PC Latency"** (2023, [link](https://developer.nvidia.com/blog/understanding-and-measuring-pc-latency);
  no newer source defines the terms): PC latency is input to frame start + frame start to present + present to
  displayed, measured by FrameView from PCL markers. The Reflex report (`sl::ReflexState::frameReport`, NVAPI
  `NV_LATENCY_RESULT_PARAMS`, [docs](https://docs.nvidia.com/nvapi/struct__NV__LATENCY__RESULT__PARAMS_1_1FrameReport.html))
  gives per-frame timestamps for simulation start, present and GPU render end.

## Design

**1. Project setting**, `rendering/streamline/frame_generation`: Off (default, upstream behaviour), 2x, 3x, 4x, Max.
Not Off turns `frame_generation` on for the window's own viewport (`SceneTree` root), like
`rendering/scaling_3d/mode` sets its scaling. The multiplier goes to Streamline as
`STREAMLINE_PARAM_DLSSG_MULTIPLIER` (2, 3, 4, or 0 for the maximum), so a game's settings menu changes it at run time
with `Streamline.set_parameter`; frame generation itself stays on `Viewport.frame_generation`, so a game turns it
off in its pause and menu screens as the guide asks. The setting does nothing without DLSS scaling, which the
documentation says.

**2. Multi frame generation**: `numFramesToGenerate = min(multiplier - 1, numFramesToGenerateMax)`, read once from
`slDLSSGGetState`; a request above the GPU's limit warns once and runs at the limit (2x on the 4090). A change of
multiplier while running re-sends the options (they take effect at the next present). Frame generation is started
with `eRetainResourcesWhenOff`, and turned off on the same viewport with it, as the guide recommends.
Dynamic Multi Frame Generation and 6x wait for a Streamline SDK update (headers and DLLs together) and are D3D12
only; the fork's benches run on Vulkan, so they are a later step.

**3. UI inputs**, the Unreal plugin's method on Godot's draw order (3D into the render target, then the canvas over
it, then a 1:1 blit to the window), `rendering/streamline/frame_generation_ui` (default on, active only while frame
generation runs):

- After the 3D frame, a compute pass copies the render target to the HUD-less texture and clears the render
  target's alpha (Unreal's ClearSceneColorAlpha).
- The canvas draws as always. Its mix blending (colour `SRC_ALPHA, ONE_MINUS_SRC_ALPHA`, alpha
  `ONE, ONE_MINUS_SRC_ALPHA`) leaves `C = U + (1 - A) * H` in colour and the UI's coverage `A` in alpha: exactly
  Streamline's composite rule, with `U` the premultiplied UI colour.
- After the canvas, a second pass writes the UI texture `(clamp(C - (1 - A) * H), A)` and puts back the alpha the
  canvas would have left over the opaque frame (`A + (1 - A) * H.a`). The presented image and the viewport texture
  are the upstream ones, bit for bit.
- Both textures are tagged per frame (`eValidUntilPresent`) through a render graph callback that declares them as
  sampled, so the graph leaves them in the layout the tags name.
- Skipped (frame generation then works from the backbuffer alone, as before): HDR 2D (a linear target converted at
  the blit, not the backbuffer's colour space), 2D MSAA, transparent windows, render targets not blitted 1:1 to the
  window (stretch modes), the canvas-as-background environment. Canvas shaders that read the screen texture's
  alpha see 0 there; switch the setting off for such a UI.
- Cost: one copy and two full-screen compute passes over an 8-bit target, and two 8-bit textures (about 29 MB at
  2560x1440). Only while frame generation runs.

**4. Measuring**: `Streamline.get_latency_report()` averages Reflex's last 64 frame reports: simulation start to
GPU render end (Reflex's game-to-render latency) and to present end, and the GPU frame time. The benches' `--fg[=N]`
takes the multiplier, `--reflex=M` sets Reflex for the frame generation off baseline (frame generation forces it on,
so off/on must both run with Reflex for a fair latency figure), and `FG_REPORT` prints rendered fps, shown fps
(rendered fps times `numFramesActuallyPresented`), status, whether the UI was tagged, and the two latencies.
Display latency itself needs FrameView on the PC (`MsPCLatency`, `MsBetweenDisplayChange`).

## Not done here, in order

1. Streamline SDK 2.14+ headers with matching DLLs: `kBufferTypeUIAlpha`, `enableUserInterfaceRecomposition`,
   `eDynamic` (D3D12 only), 6x. The DLLs are the user's (not shipped), so the header update goes with a README note
   on the DLL version.
2. Full-screen menu detection (`eEnableFullscreenMenuDetection`), once the UI tag is proven on the PC.
3. Motion blur halved under frame generation, if the fork gains a motion blur.
