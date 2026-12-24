### Changed
- Vegetation: the pictures that stand in for far plants (`PlantGenerator.add_impostors()`, far bamboo and the larger shrubs) are block compressed, BC7 or ASTC 4x4, a quarter of their memory.

### Fixed
- Vegetation: an impostor of a plant with instanced parts no longer keeps a second copy of the plant with every leaf written out, in both graphics and system memory.
