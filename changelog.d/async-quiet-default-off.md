### Changed
- `rendering/rendering_device/async_compute_quiet_main_queue` is off by default. On the RTX 4090 meadow raster it removed the main queue's 24 ms wait at frame start, but the wait moved to the next main queue dispatch beside the long async sky passes (median 39.0 off vs 39.6 ms on). It waits for the sky passes to be split into short dispatches.
