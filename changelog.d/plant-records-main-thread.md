### Changed

- `VegetationField3D.get_instances_near()` and `get_trunks_near()` no longer wait for the render thread. `SodLipFall3D` asks twice a second and `BarkDetail3D` four times a second, and each answer held the game until every queued frame was drawn.

### Fixed

- `VegetationField3D.get_trunks_near()` and `get_instances_near()` returned a rigged tree once a bone. In wind the bones' places were metres from the tree, and `BarkDetail3D` built close-up bark there.
