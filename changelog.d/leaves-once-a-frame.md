### Changed

- `LeafFall3D` and `SeedDown3D` move their leaves and seeds once a frame, over all its physics steps, instead of in each one. Falling, drifting and landing are the same; at 30 frames a second it costs about a third less (#941).
