### Changed
- Meshes drawn by clusters: plants and trees keep one copy of their triangles instead of two on desktop, with the same picture. Tools that make heavy meshes can do the same with `SurfaceTool::order_arrays_for_clusters()`. A surface whose indices are edited in place is drawn whole from then on.
