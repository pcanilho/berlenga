### Fixed

- Mobile renderer: a sky background no longer stops the render graph with "Command can't have itself as a dependency" when the opaque pass samples the sky radiance and its first layer together; the pass keeps its remaining barriers (#597).
