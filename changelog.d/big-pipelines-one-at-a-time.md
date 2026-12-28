### Fixed
- Android: an app no longer ends while several large shaders compile at the same time. The graphics driver's compiler could use up the memory maps an app may have, so on phones their pipelines are now made one after another.
