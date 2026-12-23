### Fixed

- Path tracing tetrahedral cages: a cage adds TLAS geometry rows only for the levels its copies trace, not every level of every caged surface, and copies that are neither in view nor shadowing it pick their cage level as if `rendering/pathtracing/tet_cage_lod_off_view_scale` (default 8) times farther. This removes most of the render-thread cost of `rendering/pathtracing/tet_cages`.
