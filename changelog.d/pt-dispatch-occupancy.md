### Fixed

- Path tracing: the first frames after a change to many samples a pixel no longer trace as thousands of one-row dispatches, seconds a frame. Runs of samples now cover as many pixels as they can, the first dispatches are sized to the GPU, and the cost is measured from the first trace that returns (#684).
- Rendering: GPU timestamps are no longer lost on frames that read an image back, so a run that saves every frame gets its GPU times, and the path tracer its measured cost (#684).
