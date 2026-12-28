### Changed
- Path tracing: the leaves of TreeGenerator trees that pass at most a quarter of the light count as thin casters, so most shadow rays stop at them without running their shader.
