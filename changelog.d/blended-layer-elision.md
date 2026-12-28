### Changed
- Path tracing: the code that walks through blended surfaces is left out while a scene has none, over a quarter of the ray generation shader. `rendering/pathtracing/blended_layer_elision` turns it off.
