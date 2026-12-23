### Changed

- Forward+: only the depth version that shadow cascades are drawn with writes their four clip distances and cascade index. The camera's motion and normal prepasses, the material and SDF passes and multiview no longer carry these vertex outputs, nor a second copy of the material's vertex function.
