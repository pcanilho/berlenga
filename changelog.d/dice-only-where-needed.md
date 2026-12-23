### Fixed

- Path tracing and raster tessellated displacement: only surfaces whose triangles span more than the dice rate on screen are diced, and the dice meshes' copied base triangles count against `rendering/pathtracing/displacement_triangle_budget`. A large terrain no longer makes a dice mesh for every chunk in view (several GB of video memory).
