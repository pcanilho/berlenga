### Changed
- Cached shadow cascades draw first, then copy all cached cascades together, then draw the dynamic part, so the copies share one barrier instead of one each. Setting `rendering/lights_and_shadows/group_shadow_cache_copies` (on).

### Added
- `RD_PASS_CENSUS=N` prints draws, indirect calls, dispatches, pipeline binds and barrier calls per pass, averaged over N frames.
