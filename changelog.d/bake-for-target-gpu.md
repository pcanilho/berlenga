### Fixed
- Shader baker: Mobile exports from a PC hold the weather sky's shaders that phones look for. The key depended on the editor's GPU.
- Shader baker: exports for Apple devices no longer hold the sky's compute shaders, which Metal can't compile or use.
- After an export, shaders that the editor hadn't compiled yet work without a restart.
### Added
- `--record-shaders-for ios` (or `android`) records the project's shader list on a computer with the phone's project settings, which can change the shaders.
