### Changed

- Path tracing: less processor time a frame for plants traced through tetrahedral cages. Their levels of detail are read in order instead of looked up one by one, and the cage tables stay when only an acceleration structure's address moved.
