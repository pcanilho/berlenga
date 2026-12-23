### Fixed

- Path tracing: a surface with a hand-written shader was plain white while its shader compiled. It now shows the texture, colour, normal map and roughness the shader declares until its own is ready.
- Path tracing: when shadow rays change between inline and traced, frames keep being path traced while the new pipeline builds.
- Path tracing: a material that arrives while a new pipeline is being built no longer sends every custom surface back to its stand-in look.
