### Changed
- Sun shadows (Forward+): swaying plants are drawn into the second cascade every other frame and into the far ones every
  fourth, about a quarter fewer shadow triangles in a bamboo meadow. People, cars and particles are now drawn into every
  cascade on every frame (`kept_cascades_draw_movers`, `swaying_casters_kept_from`, `far_cascades_kept_frames`).

### Fixed
- Sun shadows: a cascade kept from an earlier frame is drawn again when another view has drawn over it.
- Sun shadows: under a turning sun, far cascades prepare their next still layer in time, and once per turn of the hold.
