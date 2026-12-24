### Changed

- Path tracing: plant captures are drawn grouped by shader, material and mesh, for fewer changes of state between draws.
- Path tracing: planning a meadow's plant captures keeps its working memory from frame to frame, and the buffers that describe the captures grow by half at a time, so their bindings aren't made anew each time a few more plants are captured.
