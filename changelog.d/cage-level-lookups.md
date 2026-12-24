### Changed

- Path tracing: less processor time a frame for plants traced through tetrahedral cages. Their levels of detail are read in order instead of looked up one by one, and a kind of plant that comes into range is added to the cage tables, which were written whole each time.
