### Changed
- Path tracing: the sun's caustic photons are sent only where they can find water, one in sixteen elsewhere, so dry ground no longer pays for them in a scene that has water somewhere (`rendering/pathtracing/caustics_by_need`, on).
