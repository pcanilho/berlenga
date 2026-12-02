### Fixed
- PhysXFlowEmitter3D: an emitter without a `flow` path no longer feeds a system's own grid (waterfall mist filled the rockfall dust's grid at load).
- PhysXFlow3D: the downwind corridor leads by 1 s and the ambient wind follows the gas's own blocks, so strong wind no longer reserves empty air until the grid is full.
