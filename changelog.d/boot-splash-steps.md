### Changed
- The boot splash names the step under way (downloading, starting engine, loading scene, starting scene, compiling shaders, preparing path tracing) instead of a bare "Loading".

### Fixed
- Under the Compatibility renderer (Web included) the boot splash no longer freezes while material shaders compile: they compile in the background where the driver allows, a few per frame otherwise, and the splash waits for them.
