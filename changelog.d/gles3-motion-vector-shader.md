### Fixed

- Compatibility: the motion vector shader (XR frame synthesis) compiles again for `StandardMaterial3D` and for custom shaders whose functions read uniforms, `TIME` or the screen and depth textures.

### Changed

- Precheck: the material switches smoke builds the shader of every switch, not only of the drawn materials, and compiles each one's Compatibility motion vector stages.
