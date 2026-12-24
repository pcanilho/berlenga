### Added
- Android: a project tells the system how long its frames take on the processor and the GPU, and how long they may take at the fastest rate the phone can hold (the Performance Hint API, Android 13 and later), so the clocks follow the frame rate and not only how busy the chip is. On by default: display/window/frame_pacing/android/performance_hints.
