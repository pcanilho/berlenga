### Changed
- Path tracing: grass rest-pose records count as ray tracing geometry in the memory report, are written straight into their tiles (no share of the capture arena), and idle spare tile buffers are freed; tet cage entries are shared by every MultiMesh of one plant instead of repeated per MultiMesh (about 8x fewer geometry rows on dense grass).
