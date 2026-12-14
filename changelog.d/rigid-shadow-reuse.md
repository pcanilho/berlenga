### Added
- Positional lights keep their cached shadow when they and their casters moved together (a level slid under a still camera, a vehicle carrying its lamps, an origin shift): setting `rendering/lights_and_shadows/positional_shadow/rigid_motion_reuse`, on.

### Fixed
- A cached omni light shadow whose cube was remade (a new atlas size) drew only one of its six faces of still casters.
- A cached positional shadow drawn while its light was tightly culled to the camera kept missing casters after the camera moved.
