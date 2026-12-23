### Changed

- Animated crowds write a figure's bones only when it shows: once it has moved more than a quarter of a pixel in some view since its last pose, and at most every fourth frame while neither it nor its shadow can be seen. Set `rendering/mesh_lod/lod_change/crowd_pose_threshold_pixels` (0 poses every figure every frame); `RenderingServer.multimesh_get_animation_posed_count()` tells how many were written.
