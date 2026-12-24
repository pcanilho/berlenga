### Fixed
- WeatherMap3D: the clouds' cover map goes to the GPU from its worker; every three seconds it had cost one frame a few milliseconds of the main thread (#1126).
