### Changed
- Path tracing: the trace's first dispatches, before their cost is measured, hold 16,384 samples (was 262,144), and a sharp rise in traced geometry (a surface leaving its pending state, dense hair coming into view) counts as unmeasured again, so a dispatch sized at an old, cheaper cost no longer runs past the GPU watchdog.
