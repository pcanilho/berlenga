### Changed
- TerrainMaterial3D: the ledge shadow on cliffs (`cliff_self_shadow`) stops marching once the ray is in full shadow or clear of the relief, and works out only the relief a step needs, about 45% less noise per pixel for the same shadow. Salt bloom, snow, the soil round stones, wet sand, far stones and far ground cover cost no noise where there are none.
