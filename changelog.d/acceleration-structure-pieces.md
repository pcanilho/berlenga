### Changed
- Path tracing: a camera cut that builds many acceleration structures at once hands them to the GPU in up to eight submissions, so none comes near the time limit of Windows (`rendering/rendering_device/acceleration_structure/submission_scratch_size_mb`).
