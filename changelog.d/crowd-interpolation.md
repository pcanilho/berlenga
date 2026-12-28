### Added
- Crowds: figures moved in simulation steps are drawn smoothly between them. `MultiMesh.advance_animated_instances()` starts a step and `animated_instances_fraction` says how far along it is; the GPU blends the placements, so they are only sent at the steps (#1245).
