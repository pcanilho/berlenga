### Changed
- Asking a river for its flood mark (`PhysXRiver3D.get_high_water_at()`) refuses places off its floodplain at once instead of searching its curve; grass over a wide valley asks for tens of thousands (#1027)

### Fixed
- Changing `PhysXRiver3D.flood_peak_ratio` in a running scene takes effect without a rebuild (#1027)
- `PhysXRiver3D.get_high_water_at()` gave a flood mark to places far off the outside of a very sharp turn (#1027)
