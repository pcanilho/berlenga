### Added
- Compile gate `tools/precheck.sh`: compiles every shader variant offline, including variants this device would not build, runs spirv-val and clang in float and double, checks flag bits and records, and runs a lavapipe smoke. Also runs as CI and pre-commit hooks (#464).

### Fixed
- Multiview depth shader variants failed to compile (#464).
