### Fixed
- Path tracing uses the default texture a shader sets for a texture uniform, where the material sets none. It read plain white, so a custom shader with such a texture can look different path traced, as it already did rasterized. (#1100)
