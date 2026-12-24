### Changed
- Depth of field (box and hexagon): a small blur takes one sample a texel instead of always the quality's most, and pixels in focus stop at once when only the far blur is on. Less than half the shader work at usual blur sizes, on every renderer.
