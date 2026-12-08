### Changed
- Path tracing: the sky the camera sees is drawn after the trace, which no longer waits for the sky's passes; they run beside it on a compute queue of their own (rendering/pathtracing/sky_after_trace, on; same image).
- Rendering: the sky's half and quarter resolution passes run on an async queue of their own beside the depth pre-pass and the opaque pass, and only the sky's draw waits for them (rendering/rendering_device/async_compute_sky_screen, on; same image).
### Fixed
- Path tracing: the transparent pass's light cache no longer reads the camera's screen sky for its sky probe.
