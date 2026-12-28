### Changed

- Path tracing with many plants takes less processor time: buffers that rest are no longer followed one by one each frame, captured plants are found without a search, and the resting copies' record jobs stay on the GPU.
