### Changed
- Path tracing: a hit on a grass blade reads what the blade's capture worked out once, instead of every ground map again. Its hit shaders are 37% (camera) and 42% (bounces) smaller.
- Shaders: `RT_KEEP_0` to `RT_KEEP_2` keep 48 bytes of `vertex()`'s results per MultiMesh copy for its path traced hits.
