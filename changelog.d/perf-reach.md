### Added
- Rendering: `RenderingServer.get_perf_feature_counters()` tells how much of its work more of the speed-ups reach: shader reordering, opacity micromaps, grass patches, plants joined for ray tracing, kept sun shadows, thinned grass shadows and the ground's baked pages.
- Tools: `tools/perf_reach.py` fails when a speed-up that is on reaches less than it should in a benchmark's log.
