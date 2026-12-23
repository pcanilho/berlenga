### Added
- PhysXFlow3D: project settings `physics/physx_3d/flow/max_blocks_limit` and `max_steps_per_second` cap every Flow grid; on phones they default to 64 blocks and 30 steps a second.
- PhysXFlow3D: `get_stats()` reports `traffic_bytes`, the least memory traffic Flow's passes caused.
### Changed
- PhysXFlow3D no longer writes a NanoVDB copy of its fields unless something reads the gas on the CPU: 25 to 38 MB less GPU memory for a small grid and a seventh less memory traffic a step.
### Fixed
- Flow smoke runs again on Mesa's software Vulkan driver, which had it off since half floats were reported unsupported there.
