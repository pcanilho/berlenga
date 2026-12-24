### Added
- Mobile renderer: screen-space sun shadows where a depth prepass is drawn (`rendering/lights_and_shadows/mobile/screen_space_shadows`).

### Changed
- Mobile renderer: grass thins in the shadow maps and meshes use their shadow-only levels, as in Forward+; the sun's cascades share render passes.
