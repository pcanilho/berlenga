### Added
- `rendering/environment/sky/specialized_compute` (off by default) and the shading language's `hint_specialize`: a sky shader's compute passes get a second, smaller version with the hinted uniforms fixed at their defaults, used by itself while a material keeps them there. The image is the same (#701).
- `WeatherSkyMaterial.cloud_merged_march` (off by default): the cloud march and its lighting share one loop and one copy of the cloud density. The image is the same (#701).
### Changed
- `WeatherSkyMaterial`'s cloud shader is about a quarter smaller: point lights in clouds are read by the same loop as the rest of a sample's lighting, and the two wave cloud layers by one copy of their march (#701).
- `WeatherSkyMaterial`: clear air between the clouds costs as little with a passing shower in the sky as without one; the shape noise was read there (#701).
