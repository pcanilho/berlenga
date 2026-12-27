### Fixed
- Breaking waves' lips are drawn on phones whose GPU passes 28 vectors to a pixel, such as Adreno: the sea's shader needs 20 at most. (#1160)
- A shader's varyings handed from `fragment()` to `light()` no longer count against the device's limit. (#1160)
