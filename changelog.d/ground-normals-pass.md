### Changed
- Forward+: with ambient occlusion, screen-space reflections or GI on, the depth pass that writes normals draws the ground from its baked pages too, not with the full blend for every pixel. Any material set with `RenderingServer.instance_geometry_set_color_material()` and no pick material does the same.
