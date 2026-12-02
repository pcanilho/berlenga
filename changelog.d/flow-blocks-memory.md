### Added
- PhysXFlow3D.idle_release: an idle grid gives its memory back after a few seconds and is made again by its next emitter; get_stats() reports gpu_bytes and released.
- PhysXFlowEmitter3D.reserve_blocks: a wind-only emitter can act on the gas without reserving blocks.

### Changed
- PhysXFlow3D: the downwind corridor is sized from each source's own extent, so rockfall dust no longer runs out of blocks.
- Flow grids share their compute pipelines, so a second or remade grid starts without a stall.
