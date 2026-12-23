### Fixed

- Path tracing: a surface with a hand-written shader was plain white while its shader compiled. It now shows the texture, colour, normal map and roughness the shader declares until its own is ready.
- Path tracing: when a scene turned fog off, frames were drawn without path tracing until a new pipeline was built, up to a minute the first time. The pipeline with fog now goes on tracing the scene, without fog, until then. The same holds when shadow rays change between inline and traced.
