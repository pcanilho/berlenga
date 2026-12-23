### Changed

- `rendering/pathtracing/bounce_light_selection` also covers emissive surfaces: past a diffuse bounce a point traces one light ray instead of up to three, picked among the lamp's, the emissive surface's and the sky's samples in proportion to their light. The light's average is unchanged.
