### Fixed

- Meshes created on loading threads could crash the engine at start-up on processors with many cores: their background cluster and meshlet builds now start on the render thread.
- Shaders, materials and rock materials made or freed while others load no longer change shared lists without a lock.
- Freeing a shader while another thread made one could delete the new shader's lock, and freeing a uniform set could call the new set's callback. Turning on a shader group while shaders are freed no longer reads a freed one, and the redraw request is safe to set from any thread.
- A world or viewport made on a loading thread while a frame started could crash the engine, as could a compositor or an on-screen notifier.
- An old handle no longer logs "Attempting to use an uninitialized RID" while its place is given to a new resource.
- A warning printed without a source line read its text from freed memory.
