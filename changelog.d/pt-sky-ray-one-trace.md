### Changed

- Path tracing: the shadow ray towards the sky is traced by the function the lights' shadow rays use, with the same picture up to noise. With shader execution reordering on, the ray's own trace lost the device on an RTX 4090 in a large landscape.
