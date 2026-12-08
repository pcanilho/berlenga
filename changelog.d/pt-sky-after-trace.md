### Changed
- Path tracing: the sky the camera sees is drawn after the trace, which no longer waits for the sky's passes; they run beside it on a compute queue of their own (rendering/pathtracing/sky_after_trace, on; same image).
### Fixed
- Path tracing: the transparent pass's light cache no longer reads the camera's screen sky for its sky probe.
