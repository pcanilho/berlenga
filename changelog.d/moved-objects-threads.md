### Changed

- Meshes and MultiMeshes that only moved are updated on all cores (bounds, transforms, lights to redraw); only their places in the culling tree change on one thread.
