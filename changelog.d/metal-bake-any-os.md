### Added
- Linux, Windows and Intel Mac editors bake shaders for iOS, macOS and visionOS exports (`shader_baker/enabled`), so an iPhone doesn't turn them into Metal source at its first launch. Metal libraries still need a Mac with Xcode's Metal toolchain (#1213).
### Fixed
- A baked shader that a device can't use (an older GPU or system than it was baked for) is compiled on the device; what it draws was missing before (#1213).
