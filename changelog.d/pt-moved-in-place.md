### Changed

- Path tracing: a mesh instance that only moved is moved in place in the ray tracing scene instead of being planned and written again, about a third of the processor time for scenes with thousands of moving objects.
