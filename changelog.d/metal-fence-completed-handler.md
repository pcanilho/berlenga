### Fixed
- Metal: frame fences wait for the GPU instead of giving up after a second, failed command buffers are logged, and push constants no longer carry over between shaders or overflow their buffer.
- Metal: fixed a crash on quit when a shader library was recreated while the old one was still being freed (the shader cache is now locked and each library frees only its own entry).
