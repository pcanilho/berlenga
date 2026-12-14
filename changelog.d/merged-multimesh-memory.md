### Changed
- Path tracing: merged MultiMesh copies read the source mesh's attributes and share replicated index buffers instead of copying them per copy (40% less ray-tracing geometry memory on a grass meadow, same image).
- `RD_MEMORY_REPORT` prints a parseable budget categories line, mesh and MultiMesh buffers carry names, and `RT_MEM_STATS` prints merged triangle counts.
