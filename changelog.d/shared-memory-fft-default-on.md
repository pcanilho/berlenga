### Changed
- Ocean: `physics/physx_3d/water/shared_memory_fft` is on by default; the ocean FFT runs each line in shared memory, two dispatches a step per cascade instead of one per butterfly stage, with the same wave field.
