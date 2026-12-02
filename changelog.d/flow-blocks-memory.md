### Added
- PhysXFlow3D.idle_release: an idle grid gives its memory back after a few seconds and is made again by its next emitter; get_stats() reports gpu_bytes and released.
- PhysXFlowEmitter3D.reserve_blocks: a wind-only emitter can act on the gas without reserving blocks.

### Changed
- PhysXFlow3D: the downwind corridor is sized from each source's own extent, so rockfall dust no longer runs out of blocks.
- Flow grids share their compute pipelines, so a second or remade grid starts without a stall.

### Fixed
- PhysXFlowEmitter3D: an emitter without a `flow` path no longer feeds a system's own grid (waterfall mist filled the rockfall dust's grid at load).
- PhysXFlow3D: the downwind corridor leads by 1 s and the ambient wind follows the gas's own blocks, so strong wind no longer reserves empty air until the grid is full.
