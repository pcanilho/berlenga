### Changed
- `RockField3D` takes far less memory: its stones' groups are drawn without a node each, all stones of a shape share one collision hull, and the cliff blocks are kept in half the space. Groups are no longer found as child nodes: use `get_drawn_groups()`, or `get_meshes()`. Baked `VoxelGI` and navigation meshes still see the stones.
- A body's collision shape made without a node (`create_shape_owner(null)`), as the rock field's stones now are, still blocks and bounces `PXTGI3D`'s light. `PXTGI3D.get_traced_shape_count()` tells how many shapes it traces.
- `KinematicCollision3D.get_collider_shape()` returns null for a stone, which has no shape node: use `get_collider_shape_index()`.
