# Compaction of refitted BLASes (8 Dec)

Source: NVIDIA developer blog, "Path Tracing Optimizations in Indiana Jones: Opacity MicroMaps and Compaction of
Dynamic BLASs" (Vulkan, idTech). Every dynamic-vegetation BLAS is built once with PREFER_FAST_BUILD | ALLOW_UPDATE |
ALLOW_COMPACTION, compacted, then only refit (wind and trampling move the plants but they come back to their pose,
so no periodic rebuild is needed). Peru scene, RTX 5080: BLAS memory 1027 -> 606 MB (41%); most compacted BLASes
are 40-60% of their build size. Caveat from the post: a compacted BLAS must not be rebuilt (a new build may not fit).

Before this, RD compacted only static fast-trace BLASes (built without ALLOW_UPDATE). Our refitted BLASes are the
captured plants (classic BLAS per surface) and merged MultiMesh entries (meadow grass and plants), the largest share
of the meadow's BLAS memory.

Built (setting `rendering/pathtracing/compact_refitted_blas`, off until the 4090 A/B):
- RD `blas_create` keeps ALLOW_COMPACTION when the caller passes it with ALLOW_UPDATE (`refit_compaction`).
- A refit keeps the tree's size, so the compaction keyed on the last full build (`compaction_serial`) stays valid
  through refits; before, any refit cancelled the pending size query and copy. The copies are recorded first in the
  batch, behind a barrier, so a refit in the same batch updates the compacted copy in place.
- A full build of a compacted BLAS moves it back to full storage (as for static ones). After two such rebuilds a
  refitted BLAS stops being compacted: it is one the scheduler rebuilds (AUTO cadence or REBUILD policy), and
  compacting it would only move its storage back and forth.
- The path tracer asks for it on every ALLOW_UPDATE BLAS (`_create_blas`) and on merged MultiMeshes except particles.

Lavapipe (RD_BLAS_COMPACTION_MOVE_ALL=1, omm_foliage --mode=wind --mm --fixed-fps 30): the four swaying merges move
into compacted storage and keep refitting; the still matches the setting off at 60.8 dB (run-to-run noise).
