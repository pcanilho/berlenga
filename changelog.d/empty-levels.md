### Changed
- Levels of detail without a triangle that shows (a tree's far twigs) are left out before they are culled and drawn, on Forward+ and Mobile: 38% of the meshlet copies in a meadow's sun shadow maps (#1044).

### Fixed
- Forward+: small dots of sky in the crowns of trees near the camera. The depth prepass drew a mesh's shadow mesh at a level counted on the mesh itself, also where the shadow mesh has levels of its own (#1044).
- The count of what the compute rasterizer left to the hardware in the shadow maps read the level of another mesh, with errors in the log (#1044).
