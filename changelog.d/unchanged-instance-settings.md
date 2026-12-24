### Changed
- Rendering: setting an instance's shadow casting, shadow renderers, material override or overlay, surface material, transparency, LOD bias, motion bound, baked light flag, extra cull margin or an instance uniform to the value it already has no longer redraws its kept shadows or marks it as moving.

### Fixed
- Shadows: a changed instance uniform that shapes its caster redraws the lamps' kept shadows, as a material's own parameter does.
- Shadows: an object freed and another placed in the same frame no longer keeps the first one's shadow.
- Particles: a moving object that casts no shadow no longer redraws everything that stands still in a height field collider every frame.
