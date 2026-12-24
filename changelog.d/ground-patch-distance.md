### Fixed
- `GroundSurface3D`: from high over a steep slope the patch drew all its fine triangles (over a million) although none was as wide as a pixel. It hides by the distance to its ground, not to a box round it, and its fine triangles stop where the coarser grid's are two pixels wide. Fine triangles for ledges come only at cliffs, no longer on grassy slopes with small steps or on soft banks.
