### Added
- `physics/physx_3d/flow/light_map_cells`: how fine the maps of the light that gas blocks are. Phones take a quarter of the columns.
- `physics/physx_3d/flow/fire_light_shadows`: cube, dual paraboloid (the default on phones) or no shadows for `PhysXFlow3D.fire_light`.
### Changed
- PhysXFlow3D: the maps of the light that gas blocks skip empty air.
- Ship harbour example: spray, splashes and cannon smoke cast no shadows, which had every light near them redraw its shadow each frame.
