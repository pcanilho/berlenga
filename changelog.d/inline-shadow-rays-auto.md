### Added
- rendering/pathtracing/inline_shadow_rays_auto (on): shadow rays go inline in the frames where no traced material needs its own shadow any-hit (and no procedural or swept-sphere geometry exists); render_mode rt_opacity_albedo leaves are decided in the query from their albedo alpha. Same image, traced otherwise.
