### Fixed

- Forward+: see-through surfaces (falling snow, glass, alpha-blended cards) keep the sun in front of the sky and of shadowed ground. The screen-space sun shadows darkened them with the shadow of whatever was behind them.
- Mobile without volumetric fog, and Compatibility: rain, snow and air haze from `WeatherMap3D` keep their full thickness with distance. Most of it went to volumetric fog, which those renderers did not draw.
