### Fixed
- Paged leaves: a MultiMesh copy's cut always fills exactly the block it reserved (precise cut tests, bounded writes, an empty-entry tail the draw skips), so the draw never reads another record's words or an earlier frame's entries; page clusters' counts are clamped to the mesh stage's limits.
