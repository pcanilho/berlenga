### Changed
- Streamline headers 2.14.16 (from 2.10.0): Vulkan Reflex through `VK_NV_low_latency2` with 2.14 libraries, RR preset F, frame generation multipliers up to 6x on GPUs that allow it.

### Added
- DLSS Frame Generation user interface recomposition when the HUD-less and UI buffers are tagged (Streamline 2.11+ libraries); `Streamline.get_frame_generation_state()` reports it, the loaded library versions, and Dynamic MFG / VSync support.
