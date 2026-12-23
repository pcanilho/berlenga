### Fixed

- Path tracing: a mesh whose cluster hierarchy or pages are dropped (`mesh_set_cluster_lod()`, `mesh_set_cluster_foliage()`) is no longer traced from the freed levels by instances that stay still.
