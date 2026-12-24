### Fixed
- Mobile renderer: light from the sky and from reflection probes was cut off at 2, so a sky picture with a sun lit the scene far too weakly. Both are kept in the float format now (`rendering/viewport/mobile_color_format`).
- Mobile renderer: what a sky shader draws at half or quarter resolution, such as clouds, had only four steps of opacity.
- Mobile renderer: clear coat, the ambient light of reflection probes, and fog that takes its color from the sky got half the light.
- Mobile renderer: rough metal lost up to a third of its light, which Forward+ makes up for.
