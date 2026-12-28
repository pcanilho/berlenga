### Fixed

- `Landscape3D` builds itself from any `source` with `sample_heights()`, and from `height_image`, when the scene starts; before, only a `TerrainGenerator3D` did that and other sources stayed empty until a script called `rebuild()`. A source with a `generated` signal is followed. The editor now warns about a missing source, one without heights, and a source script without `@tool`.
