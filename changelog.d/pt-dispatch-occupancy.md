### Fixed

- Path tracing: the first frames after a change to many samples a pixel no longer trace as thousands of one-row dispatches, seconds a frame. Runs of samples now cover as many pixels as they can, the first dispatches are sized to the GPU, and the cost is measured from the first trace that returns (#684).
