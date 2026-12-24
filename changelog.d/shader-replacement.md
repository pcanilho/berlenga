### Added
- `ShaderMaterial.set_shader_when_ready()` and `Shader.set_code_when_ready()` change a shader during play without a freeze: the old one stays on screen until the new one is compiled, raster and path traced.
- `RenderingServer.shader_prepare_for_mesh()` compiles what a mesh needs before it is first shown.

### Fixed
- Coming close to water, diving into it and the first breaking wave no longer freeze the game: their shaders compile ahead.
- The sea no longer freezes the game when shore foam, waves or flow first come near, nor do trees when a fire starts.
- Loading a shader on a thread no longer translates its path traced code on the render thread.
