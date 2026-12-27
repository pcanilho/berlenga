### Changed
- A boat's wake takes one GPU step a drawn frame, however many physics ticks the frame covers. `PhysXWaterWake3D.get_step_count()` counts them. (#1163)
