### Changed
- Path traced shadow and sky rays run inside the hit shader in scenes with grass and leaves too, once every leaf's material tells the light it lets through (`rendering/pathtracing/inline_shadow_rays_auto_thin_casters`, on).
