### Changed

- `PhysXParticleFluid3D` and `PhysXGranular3D` bind 12 storage buffers instead of 15 in their compute solver, so they run on more phones. The motion is the same (#938).
- Android exports with a 32-bit architecture ticked warn when the project uses PhysX, which has no 32-bit build (#938).
