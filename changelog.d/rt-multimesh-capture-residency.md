### Fixed
- Path tracing: merged MultiMesh geometry (streamed grass and plant cells) is a resident pool with a soft budget, `rendering/pathtracing/multimesh_capture_resident_budget_mb` (1024): over it, cells no ray has reached for 30 frames are freed, least recently traced first, instead of waiting out the one-minute cache TTL while they stay alive behind a moving camera.
