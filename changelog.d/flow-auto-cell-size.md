### Added
- PhysXFlow3D `auto_cell_size` (on by default): when the gas needs more blocks than `max_blocks`, NVIDIA Flow coarsens the cells until it fits and refines them again once there is room, instead of cutting the gas off.
