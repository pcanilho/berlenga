### Added
- RenderingDevice: cluster acceleration structures (VK_NV_cluster_acceleration_structure, RTX Mega Geometry): capability query, build sizes, template, instantiate and cluster BLAS records, cluster builds in the acceleration structure batch (count from a GPU buffer), and TLAS instances of a cluster BLAS (`blas_create_from_cluster`). Vulkan only; nothing uses it yet.
