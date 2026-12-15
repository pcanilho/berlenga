### Fixed
- XR (multiview): no more uniform set and texture type errors every frame. The scene's render pass set is checked against a multiview shader, the tonemapper gets an array as its default glow, the final blit's set matches its blit mode, the cluster debug view reads one layer, and the two-layer refraction binding gets a plain texture. Precheck now runs an XR smoke frame.
