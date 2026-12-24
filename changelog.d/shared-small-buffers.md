### Changed
- Vulkan: buffers up to 64 KB, and small acceleration structures, share a few large ones, so video memory freed after a jump to another view can be used again or given back (#845).
