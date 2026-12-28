### Changed

- The terrain virtual texture bakes a frame's pages together, up to four at a time (two on Mobile), and no longer one after the other; its bake pass gets a shader without the camera's code.
- Shadow passes and material bakes no longer wait for each other through feedback buffers that none of them writes.
