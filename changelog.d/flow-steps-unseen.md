### Added
- `PhysXFlow3D.max_step` and `unseen_interval`: a slow frame no longer takes one gas step per sixtieth of a second, and gas no view can see is not drawn and steps ten times a second.

### Changed
- Gas over terrain costs less: the emitter pass tests only the boxes near each group of voxels, with the same result.
