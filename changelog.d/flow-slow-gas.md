### Added
- `PhysXFlow3D.slow_interval`: cold gas held in place by its emitters is simulated once per half cell its air crosses, not every frame. `VegetationMist3D` uses it: a quarter of the steps in light wind at 60 frames a second.
- GPU profile: "Gas drawing" names what drawing the gas costs, beside "Gas simulation".

### Changed
- The sun's and the sky's shadow maps through gas are kept until the gas steps again, not made every frame.
- Gas that neither glows nor takes the sun through Flow's own colours no longer computes Flow's self-shadow, which nothing read. Path traced gas never does.
