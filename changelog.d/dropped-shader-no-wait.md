### Fixed
- A shader that changes during play and is replaced again before it is compiled (`set_shader_when_ready()`, `Shader.set_code_when_ready()`, the sea's shader on phones) no longer holds the frame until the thrown-away one has finished compiling.
