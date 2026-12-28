### Changed

- `PhysXCloth3D` that touches the scene with an edge or a corner costs about half as much on the CPU: runs of 16 vertices with no collider near their path are skipped, as the whole cloth already was. The motion is the same, vertex for vertex (#902).
