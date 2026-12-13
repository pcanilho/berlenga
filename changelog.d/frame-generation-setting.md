### Added
- DLSS frame generation project setting, `rendering/streamline/frame_generation` (Off by default, 2x, 3x, 4x, Max), with the UI handed over separately so it is not warped in generated frames (`rendering/streamline/frame_generation_ui`) (#450).
- `Streamline.get_latency_report()`: Reflex's latency report averaged over its last 64 frames (#450).
