### Fixed

- Mesh shading: the mesh stage's clip position is declared so that glslang emits valid SPIR-V. It became a local variable of one function, which spirv-val refuses and a driver may misread.

### Changed

- Precheck: a failed SPIR-V validation prints each distinct validator message once, with how many modules it hits and which variants.
