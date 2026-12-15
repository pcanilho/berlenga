### Added
- Mesh clusters: foliage hierarchies bound the area a group may lose where the cut draws it (`rendering/gpu_driven/cluster_foliage_coverage_error`, square pixels), so distant leaves keep their coverage instead of thinning out.
- Mesh clusters: foliage hierarchies (`mesh_set_cluster_foliage()`) are built only with geometry streaming on, as nothing else reads them.
