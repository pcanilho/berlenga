### Added

- `RenderingServer.get_perf_feature_counters()` also counts how often kept sun and lamp shadows are reused, sun cascades drawn of those planned, culling jobs shared by cascades, cut-out draws without a second test, plants the colour pass leaves out, the sky's turns, effects left out of a draw, the path tracer's lighter hit shaders and the ground pages held.
- The Mobile test scene (`docs/bench/mobile_smoke`, `--measure`) reports what each speed-up did in every shot, on a phone too.
- The meadow bench waits for the grass's far colour bake before it times frames.
