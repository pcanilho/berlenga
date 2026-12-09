### Added
- Shading language: `[[dont_unroll]]` before `for`, `while` or `do` keeps the loop a loop in the compiled shader (Forward+ and sky shaders), so a large body run a few times is not copied once per iteration.

### Changed
- TerrainMaterial3D: the cliff relief and rock detail normals take their four height samples from one call site, about a fifth less fragment shader code.
