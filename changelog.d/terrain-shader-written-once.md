### Improved

- A `TerrainMaterial3D` writes its shader once after its properties are set, not once for each. Loading or copying one took seconds: on a first start of a large valley, 49 s went to the copy that `GroundSurface3D` draws round the character.
