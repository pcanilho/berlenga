# HDR output on every platform (research, 21 Dec 2026)

Question: does the engine show HDR on HDR screens on Windows, Linux, macOS, iOS and Android, and does that hold
with the path tracer, DLSS Ray Reconstruction and DLSS Frame Generation?

## What main has today (21375e38)

The engine tracks upstream 4.8-dev, so Godot 4.7's HDR output is already in:
`Window.hdr_output_requested`, `display/window/hdr/request_hdr_output` (off by default), reference/max luminance,
`DisplayServer.FEATURE_HDR_OUTPUT`, tone mappers that read `output_max_value`.

| Platform | Driver | State on main |
| --- | --- | --- |
| Windows | D3D12 | Upstream-supported path (DXGI scRGB). The path tracer does not run on D3D12. |
| Windows | Vulkan | Code path exists: WinRT `DisplayInformation` reports the screen's HDR state and luminance (no D3D12 needed), the Vulkan swap chain picks `R16G16B16A16_SFLOAT` + `EXTENDED_SRGB_LINEAR` (scRGB). Upstream docs still say "D3D12 only" because Vulkan has no display query API and hybrid laptops (iGPU presents) offer no HDR format ([#94496](https://github.com/godotengine/godot/pull/94496)). Never tested on the 4090. |
| Linux | Vulkan, Wayland | Supported ([#102987](https://github.com/godotengine/godot/pull/102987)). |
| Linux | X11 | No. X11 has no HDR protocol. |
| macOS / iOS / visionOS | Metal, Vulkan | Supported ([#106814](https://github.com/godotengine/godot/pull/106814), [#118083](https://github.com/godotengine/godot/pull/118083)). No path tracer there (Vulkan RT only). |
| Android | Vulkan | No. Upstream draft [#101977](https://github.com/godotengine/godot/pull/101977) (open since Jan 2025). |
| Web, Compatibility | GL | No. |

NVIDIA-RTX/godot (`nvidia-pt-dlss`, `nvidia-pt-dlss-dev`) has no HDR output work of its own.

## Path tracer, DLSS RR, frame generation

- Path tracer: the PT frame goes through `_render_buffers_post_process_and_tonemap`, the same tone mapper that
  takes `output_max_value`, so PT output follows the HDR headroom like raster. Fine in code; needs a 4090 check.
- DLSS SR / RR: run before tone mapping on linear HDR colour (`colorBuffersHDR = true`). Not affected.
- **Frame generation: breaks under HDR.** The Streamline DLSS-G guide (section 11.0) says DLSS-G "does NOT support
  FP16 pixel format and scRGB color space" and recommends a 10-bit HDR10 (PQ, BT.2100) back buffer. Our Vulkan HDR
  swap chain is scRGB FP16 only (upstream [#117537](https://github.com/godotengine/godot/pull/117537) is removing the
  unused HDR10 formats), so DLSS-G would report `eFailHDRFormatNotSupported` and drop out.
- **FG UI recomposition is skipped under HDR.** `Window` turns on HDR 2D when HDR output is requested, and
  `render_target_frame_generation_capture_hudless` skips HDR 2D targets. The guide wants HUD-less in the back
  buffer's colour space and warns against 10-bit alpha for the UI buffer, so the UI buffer stays RGBA8/RGBA16F
  and the HUD-less copy is encoded like the back buffer.

## What shipped games do

DLSS-G titles must present HDR10/PQ (the guide above); PC HDR games commonly add an in-game calibration
screen (paper white, peak brightness). Not yet checked title by title. Android HDR games also present HDR10 (#101977: Android's
capability API offers no linear Rec.709; `Display.isHdr()` for detection on API 24+; headroom listener).

## Proposal

1. **HDR10 swap chain** on Vulkan: `A2B10G10R10_UNORM_PACK32` + `HDR10_ST2084_EXT`, new `COLOR_SPACE_REC2020_PQ`
   in RD, PQ (SMPTE ST 2084) + Rec.709 to Rec.2020 encode in `blit.glsl` using reference/max luminance. Chosen when
   frame generation is on (scRGB stays the default otherwise), and on Android.
2. **FG under HDR:** HUD-less capture encodes PQ like the back buffer; UI buffer stays RGBA8 premultiplied;
   recomposition kept on.
3. **Android HDR** from #101977's approach on top of item 1 (Java `Display.isHdr()`, HDR/SDR ratio listener).
4. **Settings:** HDR toggle + paper white/peak in the menu (game side), HDR calibration screen.
5. **4090 checks:** Windows Vulkan HDR detection, PT/raster at 100% crop SDR vs HDR, FG status `eOk` in HDR10.

## Built (PR #592, 21 Dec)

Items 1 to 3 are on the branch: `RD::COLOR_SPACE_REC2020_NONLINEAR_ST2084` (upstream's name from #101977),
`display/window/hdr/output_encoding` (Auto, scRGB, HDR10), the PQ blit, PQ-encoded frame generation UI buffers, and
the Android port of #101977 (capabilities read on API 34+ only). Item 4 is the game's Options rows (game PR #129).
Item 5 waits for the 4090.
