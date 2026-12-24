### Changed

- Path tracing: with rendering/pathtracing/bounce_light_selection on, the one light ray of a bounce is traced from one place in the shader whether it goes to the light or to the sky, so pixels that chose differently no longer wait for two traces. Still off by default.
