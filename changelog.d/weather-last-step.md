### Changed

- `WeatherMap3D` writes what only the picture reads (cloud shadows, sky tables, gust waves) once a drawn frame, in the frame's last physics step. A frame longer than a physics tick runs several steps, and each wrote all of it: with three steps a frame the node takes less than half the processor time.

### Fixed

- The sky's low resolution table and the distant rain shafts read the clouds one physics step behind the sky itself.
