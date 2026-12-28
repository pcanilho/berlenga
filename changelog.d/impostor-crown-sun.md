### Added
- Shaders: render mode `screen_space_shadows_disabled` keeps screen-space sun shadows off a surface whose depth only stands in for its shape. Shadow maps still apply.
### Fixed
- Far tree impostors are lit by the sun as their leaves are: leaves shade each other for any sun direction, and no blocky shadow falls on the crown.
- Far tree impostors in a MultiMesh take light, depth and normals in each copy's own frame. Turned trees were lit from the wrong side.
- Impostors and the path tracer's far leaf cards cut needle sprays by their alpha instead of counting whole cards as needles.
- Far birches and other light crowns are no longer too dark: light that a leaf lets through reaches the leaves behind it, as in the path tracer.
- Far trees glint against the sun as their leaves do, and keep the right brightness with a low sun beside or behind them.
- Path traced far leaf cards and planes are no longer too bright: the shade their leaves cast on each other is baked four times finer or more.
