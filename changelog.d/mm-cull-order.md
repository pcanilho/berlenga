### Fixed

- GPU MultiMesh culling: MultiMeshes drawn in the blended pass keep their records' order (each record writes its own slot, then one workgroup compacts the list in order), so frames repeat from one launch to the next; before, survivors were appended by an atomic counter and blended in thread-scheduling order.
