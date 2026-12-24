### Changed

- Path tracing: weighing every plant against the capture memory budget and finding those with cages run on all cores.
- Path tracing: MultiMeshes whose copies move every frame are no longer kept between frames, which made the kept instances be rewritten every few frames.
