### Changed
- Vegetation: walking through planted ground costs the processor less. A plant cell's wind bound is worked out once, its records are set in one call, and the plants under a changed trample map are found through the scene's box tree.
- MultiMesh: the records buffer is made when the records are set, or before the next frame draws, so with motion vectors on it is made once and not twice.
