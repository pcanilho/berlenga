### Changed
- Mobile: a world's surfaces build pipelines only for the color formats its own views draw with. The animated boot splash and small helper viewports made every surface build them again in their formats, about half of the pipeline work before a game's first frame.
- An export with baked shaders warns when the device has to compile some itself, for example because the list from `--record-shaders` is older than the engine.
