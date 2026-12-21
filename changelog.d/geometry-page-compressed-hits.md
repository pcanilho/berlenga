### Fixed

- Path traced hits on streamed geometry pages of compressed meshes read the page's float positions as 16-bit values; they now read float positions and take the tangent angle from the page's compressed position stream.
