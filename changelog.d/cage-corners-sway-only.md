### Added

- Shaders: `IN_RT_CAGE`, true while the path tracer moves the corners of a tetrahedral cage, so `vertex()` can leave out motion that belongs to one leaf alone.

### Fixed

- Path tracing: far swaying plants traced through tetrahedral cages were torn: the cages took the thinning of their leaves with distance for wind. They also need far fewer instances now.
