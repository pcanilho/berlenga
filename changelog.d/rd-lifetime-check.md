### Added
- RenderingDevice prints "RD lifetime:" when a GPU resource is queued for disposal on a frame after that frame came round and before its pending frees, so it would be freed while the frames in flight still use it; the precheck fails on the line.
