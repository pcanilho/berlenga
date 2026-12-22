### Added
- Mobile renderer: cached sun cascades and spot/omni lamp shadows, as Forward+ keeps them: still casters drawn into a cache only where they change, moving casters drawn over it each frame; the cache is written back inside the moving casters' render pass on tile-based GPUs. Off by default (`rendering/lights_and_shadows/mobile/cached_shadows`, `cached_shadow_restore`) (#611).

### Fixed
- Mobile renderer: the shadow draw call and object counts in the viewport's render info summed every shadow pass instead of showing only the last one.
