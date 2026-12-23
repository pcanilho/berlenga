### Fixed
- `TerrainMaterial3D`: soil turned over by a height edit (a crater's bowl and ejecta) takes the turned soil scan in `mud_scan`, instead of procedural clods painted over the scans.
- `Landscape3D`: a crater's turned soil follows the depth of its ejecta and ends where the plants under it are cleared, with no bald green ring between the two. A faint mark, under 0.5, no longer clears plants.
- `GrassField3D`: far blades over a height edit, a hole or a keep-out area are built again when it changes, in a settled `still_shot` field too. They stayed standing over it before.
- `Landscape3D`: grass and plants end along the smooth edge of an edit's soil, not along whole grid cells.
