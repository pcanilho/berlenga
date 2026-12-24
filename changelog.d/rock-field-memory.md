### Changed
- `RockField3D` takes far less memory: its stones' groups are drawn without a node each, all stones of a shape share one collision hull, and the cliff blocks are kept in half the space. Groups are no longer found as child nodes: use `get_drawn_groups()`, or `get_meshes()`. Baked `VoxelGI` and navigation meshes still see the stones.
