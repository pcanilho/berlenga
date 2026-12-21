### Added
- Streamed static meshes can free their GPU vertex and index buffers while every pass draws them from geometry pages, keeping a copy in system memory and bringing them back a frame after a pass needs them (`rendering/streaming/release_mesh_buffers`, off until a 4090 A/B).
