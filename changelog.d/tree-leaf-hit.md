### Changed
- Path tracing: a hit on a tree leaf no longer works out its flutter, which traced leaves do not have. Hit shaders of tree leaves are 28% smaller and read memory half as often.
- Path tracing: snow on leaves and bark sparkles as on other surfaces, each grain a facet, where it had the coarser raster sparkle.
