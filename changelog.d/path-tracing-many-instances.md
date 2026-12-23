### Changed

- Path tracing plans vertex captures faster in scenes with many instances.

### Fixed

- Texture streaming no longer remakes its feedback buffer, and every binding that uses it, each frame when the scene has no streamed textures.
