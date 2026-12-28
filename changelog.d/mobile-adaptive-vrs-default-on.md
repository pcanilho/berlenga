### Changed
- Mobile: adaptive variable rate shading is on by default where the device has a shading rate attachment (`rendering/vrs/mode.mobile`; a project's own `rendering/vrs/mode` still counts for Mobile), and water, glass and other materials that read the screen follow it (#1106).
### Added
- `RenderingServer.get_perf_feature_counters()` counts the tiles adaptive shading rates rated, those shaded at a lower rate and the share of pixels shaded (`rate_tiles`, `rate_tiles_coarse`, `rate_shaded_percent`) (#1106).
### Fixed
- `rendering/vrs/mode` set for one platform only (such as `mode.mobile`) left Vulkan devices without their shading rate attachment (#1106).
- Mobile: with `rendering/vrs/mode` set, what loaded before the first picture compiled its pipelines twice (#1106).
