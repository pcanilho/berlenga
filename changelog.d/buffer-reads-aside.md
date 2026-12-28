### Fixed

- Meshes read back from the graphics card while a scene runs, such as by plant generators and the world cache on worker threads, no longer make the frame wait for every frame in flight: they are copied on the card's transfer queue, beside the frame.
