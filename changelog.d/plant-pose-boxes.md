### Changed

- Plants of a VegetationField3D are culled by boxes that hold their real poses (PlantGenerator.get_pose_aabb(), RenderingServer.mesh_set_motion_bounds()): up to ten times narrower, so hidden plants leave the depth prepass and the shadows.
