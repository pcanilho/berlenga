### Changed

- The path tracer's hit shaders compile to less code: loops marked `[[dont_unroll]]` keep the mark there, the ground's value noises take their corners in one loop, and a hit reads its triangle once instead of up to four times.
