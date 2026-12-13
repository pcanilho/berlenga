### Fixed
- Path tracing: the radiance cache resolves in its own dispatch before the trace, so a path never reads a cell while it is being resolved and a still frame repeats exactly from launch to launch.
