### Changed
- Path tracing: while no gas volume is published and caustics would not run, the traced variant compiles the raygen without them, so it needs fewer registers and spills less.
