### Changed
- Main queue copies and compute dispatches stay out of async compute windows: the async fill moves only draws beside async work, and async groups start after the copies and dispatches that open the frame. On NVIDIA, a main queue copy or dispatch beside async compute waits for the async dispatch in flight. Setting `rendering/rendering_device/async_compute_quiet_main_queue` (on), env `RD_ASYNC_QUIET`.
- The sky's async group gets its own compute queue, apart from acceleration structure builds, where the queue family has one to spare. `RD_ASYNC_COMPUTE_QUEUES=N` caps the async queue count for A/B runs.

### Added
- Compute lists recorded outside any label are named after their shader in GPU markers and the pass census ("Unlabelled compute (shader)"). NVIDIA Flow names each pass ("Flow <pass>"). `RenderingDevice::compute_list_set_debug_name()` (C++) names a list explicitly.
