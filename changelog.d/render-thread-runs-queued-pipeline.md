### Fixed

- A draw that needs a pipeline queued at low priority compiles it at once, instead of waiting for a free worker. While a scene's shaders compiled on a first start, the loading screen could stand still for seconds.
