### Fixed
- Godot Physics 2D and 3D: a time scale of 0 no longer steps the solver, which divides by the step. Kinematic and jointed bodies got NaN velocities and logged `The axis Vector3 (nan, nan, nan) must be normalized`.
