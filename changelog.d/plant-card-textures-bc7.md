### Changed
- Plants: ray cards and far ray planes bake 2048 textures compressed to BC7 where the build can encode them, at the memory of the old 1024 RGBA8 ones, so far crowns stay sharp to about twice the distance. `PlantGenerator.add_ray_cards` atlas_size 0 picks the size.
