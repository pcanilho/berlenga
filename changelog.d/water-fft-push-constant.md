### Changed
- PhysXWaterSurface3D's per-stage ocean FFT takes its pass on a push constant and runs with the spectrum's evolution in one compute list, so no buffer copy sits between its passes. The water solver's shaders and pipelines carry names for GPU captures.
