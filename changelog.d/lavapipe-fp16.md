### Fixed

- Vulkan: on Mesa lavapipe, half floats are reported unsupported, so the Mobile renderer builds its 32-bit scene shaders there; lavapipe's half-precision build lost the direct light of built-in materials (dark and flat). `BERLENGA_LAVAPIPE_FP16=1` keeps half floats on to recheck newer Mesa versions.
