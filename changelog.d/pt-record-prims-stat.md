### Fixed
- The path tracer's primitive count for MultiMesh records written on the GPU now counts the level of detail each record traces and leaves out culled records, instead of the full mesh for every record.
