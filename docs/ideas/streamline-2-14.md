# Streamline 2.10.0 to 2.14.16, and Reflex 2 (Frame Warp)

Research note, 13 Dec 2026, written before the upgrade it describes. The fork shipped Streamline 2.10.0 headers
(the NVIDIA-RTX/godot port, 2 Nov 2026, still ships 2.10.0, so there is nothing upstream to cherry-pick). The
libraries (DLLs) are the user's own and are never in the repository.

## Sources (newest first)

- **NVIDIA Reflex 2 launch**, 10 Dec 2026: THE FINALS is the only title with Frame Warp; all GeForce RTX GPUs,
  driver 621.47; incompatible with DLSS Frame Generation for now; recommended at 70 fps and above. NVIDIA will open
  the SDK to developers "soon", no date, and no graphics API is named
  ([Guru3D](https://www.guru3d.com/story/nvidia-reflex-2-launches-across-all-rtx-gpus-with-frame-warp/),
  [GamingOnLinux](https://www.gamingonlinux.com/2026/12/nvidia-reflex-2-released-with-the-finals-as-the-first-supported-game/),
  [Nacionale](https://www.nacionale.com/en/articles/when-will-valorant-get-nvidia-reflex-2-frame-warp-which-games-next)).
  NVIDIA's Reflex developer page still says "Sign up to be notified when Frame Warp is available for general
  integration" ([developer.nvidia.com](https://developer.nvidia.com/performance-rendering-tools/reflex.md)).
- **Streamline 2.14.16** (NVIDIA-RTX/Streamline `main`, 16 Oct 2026, newest tag; `changelog.txt`, programming guides
  for DLSS-G and Reflex). Releases between: 2.10.3, 2.11.1, 2.12.0, 2.14.1, 2.14.16.

## What changed that touches this fork

| Release | Change | Effect here |
|-|-|-|
| 2.14 | `sl.reflex` on Vulkan uses `VK_NV_low_latency2` when the device has it, NvAPI v1 otherwise; pre-Turing Vulkan Reflex dropped | Picked up with 2.14 libraries: the engine loads Vulkan through the interposer's `vkGetInstanceProcAddr`, so SL adds the extension and hooks swap chain creation itself. Nothing to change in the engine. Needs a 4090 latency A/B. |
| 2.14 | DLSS-RR transformer preset F, new default | `rendering/streamline/dlss_ray_reconstruction_preset` already lists F; PR 487's narrowed list (?, D, E) must gain F. |
| 2.14 | `sl.dlss_g` fixes on Vulkan: crash when the window is made after the swap chain; FG on/off transition crash; log flood on focus changes | Free with 2.14 libraries. |
| 2.14 | DLSS 3D-guided neural rendering plugin `sl.dlss_nr` (`kFeatureDLSS_NR`, uplift buffers) | Not used. Later research item, not this change. |
| 2.12 | VSync wrongly detected on Vulkan swap chains (`sl.dlss_g`); `eAuto` never activated; excess latency with VSync on and FG off | Free with 2.12+ libraries. |
| 2.12 | `kBufferTypeResponsivityMask` for DLSS-RR | Not used yet. |
| 2.11 | `DLSSGOptions::enableUserInterfaceRecomposition` (was `bReserved16`) | Set when the HUD-less and UI buffers are tagged and `sl.dlss_g` is 2.11+ (guide 6.6). |
| 2.11 | Dynamic Multi Frame Generation (`eDynamic`, `dynamicTargetFrameRate`), VSync with FG | D3D12 only in 2.14 (guide 6.3, 22.5). The fork renders through Vulkan: reported in the state, not offered. |
| 2.11 | Up to 6x (`numFramesToGenerateMax` 5) on RTX 50 with DLSS 4.5 | Script multiplier clamp raised from 4x to 6x; "Max" already asks the GPU. 4090 stays 2x. |
| 2.10.3 | Crash fix in FG state transitions | Free. |
| all | SR presets: E and F back as deprecated values, L and M documented as the Ultra Performance and Performance defaults | Enum values unchanged (F=6, L=12, M=13): the letter mapping in `dlss.cpp` stays right. |

Header-only changes the engine does not use: `uint2`, `Resource::internalFlags`, new PCL markers, `sl_pcl.h` now
includes `sl.h`, `kStructVersion5..7`.

## Risk list

1. **Older user DLLs.** Streamline structs are versioned and `slInit` only records the host's SDK version, so 2.10
   libraries keep working with 2.14 headers. One exception: 2.10's `sl.dlss_g` reads
   `enableUserInterfaceRecomposition` as a reserved field. The engine reads each plugin's version
   (`slGetFeatureVersion`) after device creation and sets the field only for `sl.dlss_g` 2.11+.
2. **Mixed DLLs.** Copy the whole 2.14.16 release set (`sl.*.dll`, `nvngx_dlss*.dll`) together; the interposer only
   loads OTA plugins when all requested ones have updates (2.10 change). The startup line
   `Streamline headers 2.14.16, plugins: ...` shows what loaded.
3. **Vulkan Reflex path change.** Low Latency 2 replaces the NvAPI path on Turing and newer. Reflex modes,
   `reflex_frame_limit_us`, PCL markers and `Streamline.get_latency_report()` use the same API, but the numbers may
   move: measure Off / On / Boost before and after on the 4090.
4. **FG pacing.** The open "fullscreen 1:1" FG issue (docs/ideas/frame-generation.md) may change with the 2.12/2.14
   Vulkan VSync and swap chain fixes: rerun the windowed and fullscreen FG lines.
5. **UI recomposition** costs some GPU time and memory (guide 6.6). `BERLENGA_FG_UI_RECOMPOSITION=0` turns it off
   for an A/B; crops of HUD text over moving scenery decide the default.
6. **D3D12.** The engine's D3D12 driver compiles against the same headers but is not built in the cloud check
   (no Agility SDK there); Dynamic MFG and VSync with FG would be D3D12 work.

## Reflex 2 (Frame Warp): stopped

Not available to integrate, on any API:

- No public SDK (NVIDIA: "soon"; developer page: notify-me sign-up).
- Streamline 2.14.16 declares `kFeatureLatewarp = 6` and late-warp PCL markers, and its Reflex plugin accepts camera
  data (`slReflexSetCameraData`, `slReflexGetPredictedCameraData`, unchanged since 2.10), but there is no latewarp
  header, plugin source, programming guide or packaged DLL; the late-warp marker code is compiled out
  (`SL_REFLEX_LATE_WARP`).
- Nothing says Frame Warp runs on Vulkan; the only shipped title is D3D12.
- It does not work with DLSS Frame Generation yet, which the fork offers.

A copy built from the camera-data API would be a guess at NVIDIA's warp and inpainting, so it is not built. When the
SDK ships: read its guide, check Vulkan support, then add `rendering/streamline/reflex_mode` value 3 (Frame Warp)
with the camera data from the render thread's camera.

## 4090 checks (for the next grouped run)

Same build, user DLLs swapped from 2.10 to 2.14.16 between launches (or 2.10 build vs this build with 2.14.16 DLLs):

- SR: meadow raster at 0.5 and 0.333 scale, presets ? and K, 100% crops before/after (must match within noise).
- RR: meadow PT, presets ? (now F) and E, crops before/after.
- FG: raster, `--fg=2`, windowed and `--window=exclusive`; `presented_total/rendered_total` (expect 2.00), HUD crop
  with recomposition on and `BERLENGA_FG_UI_RECOMPOSITION=0`.
- Reflex: `--reflex=0/1/2`, `Streamline.get_latency_report()` sim_to_render_end and sim_to_present_end before/after.
- Startup line lists all plugins at 2.14.16.
