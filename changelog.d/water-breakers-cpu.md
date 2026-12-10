### Changed
- PhysXWaterSurface3D's plunging lips cost about a fifth less main-thread time, with the same geometry: the ocean's two displacement reads and the shore grids read at one point share their cell lookup, the lips' working arrays are kept between ticks, and nodes that can never break are left out of the per-tick walk.
