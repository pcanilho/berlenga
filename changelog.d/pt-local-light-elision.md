### Changed
- Path tracing: scenes lit by the sun and sky alone compile lamps and glowing surfaces out of the hit shaders, so they need fewer registers. The first lamp brings the code back in the frame it appears.
