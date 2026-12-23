### Fixed
- `TerrainMaterial3D`: soil turned over by a height edit (a crater's bowl and ejecta) takes the turned soil scan in `mud_scan`, instead of procedural clods painted over the scans.
- `Landscape3D`: a crater's turned soil follows the depth of its ejecta and ends where the plants under it are cleared, with no bald green ring between the two. A faint mark, under 0.5, no longer clears plants.
