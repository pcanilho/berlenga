### Fixed
- `GrassField3D` draws right on iPhones, iPads, Macs and Adreno phones. Its shader passed more values than their GPUs allow, so the blades came out as grey shards.
- No crash when a game closes in the moment after new meshes appear, while their data is still being read back.
