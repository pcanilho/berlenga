### Changed

- Path tracing: MultiMeshes that move as a whole (a train, a street sliding past) are placed on the worker threads, as is the test for tiny far geometry, and long lists of changed records are no longer sorted by comparing.
- `PhysXHair3D` looks its skin's bones up once instead of each frame, and takes one pose where body and binding share a skin.
