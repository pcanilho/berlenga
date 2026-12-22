### Fixed

- Path tracing: many samples a pixel (a 16 sample still) no longer crawl at about 12 s a frame while the cost is unmeasured. The trace now splits samples into runs of one sample over the whole frame, and no dispatch holds fewer invocations than the GPU keeps in flight (read from the driver on NVIDIA and AMD under Vulkan).
