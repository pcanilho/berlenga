### Changed

- Path tracing: a MultiMesh that only moves, as one that slides or turns with its node, is moved in place in the traced scene instead of being gathered and written again every frame.

### Fixed

- Path tracing: a mesh that came from very far towards the camera could stay invisible to it while it moved.
