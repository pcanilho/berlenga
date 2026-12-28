### Fixed
- Vulkan: pipelines that discard every primitive, such as path tracing's vertex capture, no longer carry a fragment stage, which the specification forbids.
