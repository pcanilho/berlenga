### Changed

- Path tracing: mesh instances whose shape their shader makes (terrain and ground pieces) keep their acceleration structure instances from frame to frame while that shape does not change. They were written again every frame.
