### Fixed
- Mobile: a spatial shader whose `fragment()` or `light()` calls a function of its own that reads `TIME` compiles again. Broken since 0.1.2. (#1288)
