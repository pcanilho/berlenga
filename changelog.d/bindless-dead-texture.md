### Fixed
- Path tracing: a texture freed while the bindless texture table was waiting for its rebuild after a streaming swap no longer fails the table every frame (the path tracer never got its textures and scenes never settled); its slot reads the default texture instead.
