### Added
- `RenderingServer.mesh_set_cluster_foliage_cards()` and `PlantGenerator.set_cluster_foliage()`: streamed foliage pages keep leaf cards out of the cluster simplification and drop each group of cards only once the plant shader's card reduction has shrunk all of them, so whole vegetation fields draw the same leaves from pages as from the vertex path (no thinner horizon, no pop where plants swap to pages).

### Changed
- Plant shader: the card reduction also runs on streamed page draws.

### Fixed
- Streamed MultiMesh copies: record room counts each copy's root rows and is kept per copy, so jobs of meshes with many root rows no longer overflow and draw only their roots.
