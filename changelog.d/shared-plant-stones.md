### Changed
- `VegetationField3D` and `GrassField3D` that read the same `rock_field` share one compact list of its stones, where each field kept two copies of its own. `RockField3D.get_obstacles_version()` tells when the stones were placed again.
