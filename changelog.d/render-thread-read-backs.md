### Changed

- Rendering server on its own thread (`--render-thread separate`): `RenderingServer.material_get_param()` answers from a copy kept on the caller's side once a parameter has been read, instead of waiting for the render thread each time.
- WeatherMap3D: the cloud, sky and shaft passes no longer read the sky's parameters back from the render thread every frame.
- `RenderingServer.get_rendering_not_ready_reasons()` off the render thread: while rendering is not ready, the last answer is returned and asked again meanwhile, so a loading screen that asks every frame no longer waits for one. "Ready" is always a new answer.

### Added

- `BERLENGA_SERVER_SYNC_STATS=N`: names the main thread's calls that waited for a server on its own thread, and their callers.
