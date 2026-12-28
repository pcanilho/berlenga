### Changed
- Path tracing: the sun's caustic photons are sent in a pass of their own before the trace, those that only look for water packed together, instead of at the head of every pixel's path (`rendering/pathtracing/caustics_own_pass`, on).
