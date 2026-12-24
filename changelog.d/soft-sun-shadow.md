### Fixed

- Sun shadows with `DirectionalLight3D.light_angular_distance` above 0 (Forward+): the blur is now as wide as a sun of that size makes it, the same as path tracing. It used to change with the camera's position in the world and speckled lit surfaces slanted to the light.
