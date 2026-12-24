### Changed
- Sun shadows: with `rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame`, the far cascades take turns, one on even frames and the next on odd ones, instead of all being drawn on even frames. The work is the same and the frame time no longer swings from one frame to the next.

### Fixed
- A cached far cascade kept from the last frame starts over at its turn when the light changed in between. The change was marked as handled by the cascades drawn that frame.
