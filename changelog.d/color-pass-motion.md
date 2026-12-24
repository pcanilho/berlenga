### Changed

- Plants drawn by MultiMesh write their motion vectors in the color pass, for the ones that show, so the depth prepass works out their wind once instead of twice (`rendering/gpu_driven/color_pass_motion_vectors`).
