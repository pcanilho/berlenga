### Fixed

- Path tracing on lavapipe (Mesa up to 26.2): live particles that follow dead ones are drawn. The driver loses active triangles that come after inactive ones, so there dead particles collapse to a point at the emitter. Other drivers keep them out of the tree as before.
