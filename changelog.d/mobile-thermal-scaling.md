### Added
- Thermal state on `OS` (`get_thermal_state()`, `get_thermal_headroom()`, `thermal_state_changed`) from Android's thermal API and Apple's `thermalState` (#610).
- Thermal steps in the quality ladder (`rendering/quality/thermal/*`, off): a hot device caps dynamic resolution's scale first, then the frame rate (#610).
- Dynamic resolution on the Mobile renderer under FSR 1 or Snapdragon GSR 1 (#610).
- Snapdragon GSR 1 spatial upscaler (`Viewport.SCALING_3D_MODE_GSR`), one fragment pass; FSR 1 now runs on the Mobile renderer (#610).
- Phone rows in the quality ladder under the Mobile renderer: texture budget, sun shadow atlas, fog grid, SDFGI cascades (#610).

### Fixed
- Mobile volumetric fog stays off with a warning on devices without RGBA16F storage images (#610).
