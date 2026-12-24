### Changed

- `PhysXRiver3D` answers at once for places away from its water, without searching its curve. Every water lookup (`WorldWater`) in a scene with rivers costs less: seeds, leaves, spray, snow and floating bodies. The answers are the same (#922).
