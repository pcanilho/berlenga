### Changed

- Drifting seeds: what each seed asks of the wind and the ground is read on worker threads, and they are sent to the renderer once a frame, not on every physics step.
