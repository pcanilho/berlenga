### Fixed

- Metal: GPU times are measured. `viewport_get_measured_render_time_gpu()`, captured timestamps and the profiler read 0 before. Apple GPUs give a time per pass; where the GPU can't, the time of the whole frame.
