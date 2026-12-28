### Changed

- Walking on ground that takes prints costs less where the ground's patch moves along (`GroundSurface3D`): heights ahead are read on a worker thread, what is known already is moved in place, and the water over the new strip is asked over half a second.
