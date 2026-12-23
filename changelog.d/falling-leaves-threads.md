### Changed

- `LeafFall3D` steps its leaves on every core and uploads them once a drawn frame, only as many as there are, instead of one by one on the main thread and once per physics step. The leaves fall exactly as before.
