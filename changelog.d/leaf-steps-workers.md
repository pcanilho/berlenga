### Changed

- `LeafFall3D`: the ground and the water under each leaf are looked up on the worker threads, as is the list of leaves drawn. The leaves are the same to the bit (#917).
- `TerrainDataMap3D`: its water heights are read on the worker threads when many are asked for at once (#917).
