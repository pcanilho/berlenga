### Fixed

- Path tracing: `rendering/pathtracing/tiny_far_cull` measures a merged MultiMesh, a mesh of several surfaces and an uncompressed mesh by all of their geometry, so grass fields and trees' merged leaves keep their shadows.
- Path tracing: an instance that `rendering/pathtracing/tiny_far_cull` had taken out of the shadow and bounce rays comes back when the camera nears it, also after a long flight or a change of its mesh.
- Path tracing: `rendering/pathtracing/tiny_far_cull` stands back in scenes whose lights need all six shadow-caster groups, instead of giving some objects the shadows of the wrong lights.
