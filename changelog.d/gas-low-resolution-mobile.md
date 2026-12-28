### Changed
- PhysXFlow3D: the Mobile renderer draws gas at half the resolution, only over the part of the view it covers, and blends it into the frame along the edges of what stands in it (`physics/physx_3d/flow/mobile_resolution_divisor`, 1 for the full resolution).
