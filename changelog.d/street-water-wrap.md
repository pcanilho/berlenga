### Added
- `StreetWater3D.shift_frame()`: a street that slides past and wraps to its next stretch keeps its water, waves and all (#756).

### Changed
- StreetWater3D measures the beds of its whole window on the worker threads when it starts over: about a fifth of the time on 4 cores (#756).
- Frame cost log: the time after a pass's closing mark reads `(after X)`, not `< X`, which passed for the pass itself (#756).
