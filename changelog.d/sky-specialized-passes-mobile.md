### Changed
- Mobile renderer: a sky's lower resolution passes, such as `WeatherSkyMaterial`'s clouds, are drawn by small versions of the shader made for the material's settings and compiled in the background, with the same image. The app no longer stands still while they compile, and a phone runs a fraction of the code (`rendering/environment/sky/mobile/specialized_passes`).
