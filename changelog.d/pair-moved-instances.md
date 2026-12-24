### Changed

- Rendering: moving many objects at once takes less CPU time. A frame's moved objects are matched with lights, probes and decals in one pass over several threads, and only the matches that changed are written.

### Fixed

- Rendering: an object whose layers changed kept its old matches with lights that light only some layers, and could go on using a light after it was freed.
