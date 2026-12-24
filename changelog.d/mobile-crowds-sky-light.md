### Changed

- Mobile: terrain and other materials that check `IN_DEPTH_ONLY_PASS` skip their colour work in shadow maps and the depth prepass, as on Forward+.

### Fixed

- Mobile: volumetric fog and SDFGI take the sky's full light. They took half, so fog and indirect light under an open sky were too dark.
- Mobile: `RenderingServer.sky_bake_panorama()` returns the sky's own brightness instead of twice it. Water mirrored a sky twice as bright, and lightmaps baked with Mobile took twice the sky's light.
- Animated MultiMeshes whose mesh has eight bone weights a vertex draw on Forward+ and Mobile; they were invisible.
- Compatibility: omni and spot lights draw their shadows again while an animated MultiMesh plays; the shadows stood still.
- Mobile with `rendering/lights_and_shadows/mobile/cached_shadows` off: a still lamp's shadow follows the plant form (near or far) in range as the camera moves.
