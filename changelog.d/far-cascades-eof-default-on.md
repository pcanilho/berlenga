### Changed
- Sun shadows: `rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame` is on by default; the far cascades redraw every other frame while the sun and camera hold still (shadow pass 4.91 -> 4.53 ms on an RTX 4090 meadow, no visible change).
