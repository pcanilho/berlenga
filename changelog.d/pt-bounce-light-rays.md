### Added
- Path tracing: rendering/pathtracing/bounce_light_selection (off by default): a point a path reaches after a diffuse bounce traces one light ray instead of two, keeping either its sun/lamp sample or its sky sample in proportion to the light each would bring; the expectation is unchanged.
- Path tracing: rendering/pathtracing/ser_termination_hint (off by default): shader execution reordering also groups the bounce hits that will likely end in the radiance cache apart from those that shade on; the image is the same.

