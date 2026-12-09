### Changed
- PhysX: concave and convex collision meshes are cooked on the thread that loads them (a streamed cell, a threaded scene load) instead of on the main thread, shared by content, and kept cooked on disk (`physics/physx_3d/cooking/cook_on_loading_threads`, `physics/physx_3d/cooking/disk_cache`). `PhysX.get_cooking_stats()` reports cooks, disk loads and main-thread cooks.
