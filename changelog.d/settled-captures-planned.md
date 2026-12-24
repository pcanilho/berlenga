### Changed

- Path tracing: which vertex captures of mesh instances (terrain and ground pieces) are still current is decided on worker threads, and the render thread only binds those.

### Fixed

- Path tracing: terrain and ground pieces that kept their acceleration structure instances were planned on worker threads and then again on the render thread, as their materials weren't marked as used.
