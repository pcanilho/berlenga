### Changed

- The path tracer's sky visibility ray is traced at the end of the closest hit with the lights' shadow rays, so a hit keeps about 30% less in memory across its rays (`rendering/pathtracing/sky_ray_at_end`, on, restart).
