### Fixed
- Path traced frames could hang or lose the device on discrete GPUs after the acceleration structure scratch buffer shrank (a frame still in flight kept building with the freed buffer).
