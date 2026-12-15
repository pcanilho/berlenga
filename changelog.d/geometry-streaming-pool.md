### Added
- Geometry streaming groundwork: self-contained cluster pages, a fixed video memory pool with coarse-to-fine loads and fine-to-coarse eviction, page files on disk read on worker threads, and the per-group allocator for cluster acceleration structures; not yet used by any mesh (rendering/streaming/geometry_pool_mb, max_page_uploads, min_page_age_frames) (#522).
