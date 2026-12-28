### Changed
- Depth-only passes compile a material's `fragment()` only up to its last statement that may discard or write `DEPTH`. The second refraction layer of the water needed its whole surface shader for that, half a minute of driver time on a first start.
