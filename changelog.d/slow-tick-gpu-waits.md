### Added
- Slow tick trace (`BERLENGA_SLOW_TICK_MS`): slow steps now name the time their nodes spent inside RenderingServer and PhysicsServer calls, the slowest calls, and each RenderingDevice wait on the GPU outside frame pacing ("GPU WAIT" lines: synchronous readbacks, a full staging buffer, local device syncs; threshold `BERLENGA_GPU_WAIT_MS`).
