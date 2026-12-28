### Changed

- Shader baker: exports for Metal hold the scene shaders in half precision only, the one every Metal device uses. (#1200)

### Fixed

- Shader baker: Mobile exports hold the shaders of ambient occlusion, contact shadows, subsurface scattering, temporal upscaling and the boot splash, instead of leaving them to the device. (#1200)
- Mobile no longer compiles the shaders of SSIL and screen-space reflections when ambient occlusion is first drawn. (#1200)
