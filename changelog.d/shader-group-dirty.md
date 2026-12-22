### Fixed

- Fixed materials drawing nothing when a shader group (such as the terrain page bake) was turned on right after their shader code changed: the other groups kept variants compiled from the old code, so the material's textures bound one or more slots off.
