### Changed
- Terrain: rivers cut through the droplet-eroded ground wind as Kinoshita curves (wavelength about 11 bankfull widths, sinuosity from the valley's gradient), their beds tilt across each bend to a pool under a cut bank and a point bar inside, and the erosion tiles' relief no longer stands as mounds along a river's working belt.

### Fixed
- PhysXRiver3D: water reads from worker threads (height, depth, flow, high water) no longer crash while the river rebuilds; they read the last finished build and live window as published snapshots.
