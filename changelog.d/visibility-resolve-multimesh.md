### Added

- `rendering/forward_clustered/visibility_resolve_multimesh` (off by default): the Forward+ colour pass shades MultiMeshes, plants moving in the wind included, from the depth pre-pass's triangle IDs, one draw per material over the screen tiles that show it, instead of drawing their triangles a second time.

### Changed

- Plant materials take each leaf's and stem's wind phase from an exact integer hash of what the mesh and the instance store, so every pass and shader poses a leaf the same. Which leaf flutters when differs from before; how much and how fast does not.
