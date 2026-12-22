### Changed

- The water nodes (`PhysXWaterSurface3D`, `PhysXRiver3D` and the rest) moved into their own `water` module, which needs no PhysX SDK, so they build on Android, iOS, macOS and the web. Class and setting names are unchanged (#595).

### Added

- Screen-space ambient occlusion on the Mobile renderer (`Environment.ssao_enabled`): a depth prepass, normals rebuilt from depth and Forward+'s SSAO, read as ambient occlusion in the scene shader. Works with MSAA; off leaves Mobile unchanged (#595).
