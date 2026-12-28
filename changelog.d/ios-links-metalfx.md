### Fixed

- iOS export: the app links MetalFX, so the MetalFX scaling modes no longer fall back to FSR 1 or GSR 2 on iPhones that have it. (#1274)
- Metal: MetalFX's passes have a GPU time of their own in the profiler. (#1274)
- MetalFX scaling no longer loses a frame's picture where it is the first work in a command buffer. (#1274)
