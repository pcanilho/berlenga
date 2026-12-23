### Fixed

- Meshes created on loading threads could crash the engine at start-up on processors with many cores: their background cluster and meshlet builds now start on the render thread.
- Shaders, materials and rock materials made or freed while others load no longer change shared lists without a lock.
- A warning printed without a source line read its text from freed memory.
