### Changed

- Path tracing: ray tracing structures are built on the async compute queue only in frames that have something to draw beside them (`rendering/rendering_device/async_compute_builds_beside_draws`, on). Elsewhere the hand-over between queues cost time and saved none.
