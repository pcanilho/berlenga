### Changed

- Ground, ripples and falling leaves cost less in each physics step: a ground readback unpacks only the tiles that changed, the ripple map is uploaded once a drawn frame, and vegetation fields are found without searching the scene.
- Wind ripple steps run on a worker thread by default (`ground/ripples/step_mode`).

### Fixed

- Falling leaves keep their motion vectors when another leaf disappears: each keeps its place in the MultiMesh while it lives.
