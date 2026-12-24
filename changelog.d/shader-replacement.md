### Added
- `ShaderMaterial.set_shader_when_ready()` and `Shader.set_code_when_ready()` change a shader during play without a freeze: the old one stays on screen until the new one is compiled, raster and path traced.

### Fixed
- The sea no longer freezes the game when shore foam, waves or flow first come near, nor do trees when a fire starts.
- Loading a shader on a thread no longer translates its path traced code on the render thread.
