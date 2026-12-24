### Added

- `RenderingServer.get_perf_feature_counters()` returns what each speed-up did in the last frame (instances culled, path tracer slots kept, micromaps in use, shadow views masked, the sky's compute version, radiance cache cells ready, async compute groups, streamed texture memory), and the grass and landscape benches print it as a `PERF_FEATURES` line after their timed frames.
