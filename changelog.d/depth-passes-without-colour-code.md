### Changed

- Depth-only passes and shadow maps no longer carry a material's code after its last `discard`, unless they cut by its alpha or take its depth. Water seen in raster ran its whole colour shader a second time there on NVIDIA cards.
