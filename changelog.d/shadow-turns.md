### Added

- `rendering/lights_and_shadows/directional_shadow/far_cascades_measured_turns` (on): the sun's shadow cascades kept between frames are drawn in the frames with the most room, by the GPU's times, so that frames take the same time. How often each is drawn is the same (#951).
