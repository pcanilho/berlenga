### Fixed

- Reading a mesh surface back (`RenderingServer.mesh_get_surface()`, `ArrayMesh.surface_get_arrays()`) waits for the GPU once instead of once per buffer and level of detail.
- Path tracing: a grass tile written on the GPU and traced from its rest variants is no longer read back to the CPU, which stopped the renderer once per new tile and kept a second copy of its records.
