### Changed

- Render thread: calls that only set state (draw commands, instances, lights, cameras, particles, shader globals) no longer wake it one by one.
- Skeleton3D: sends all its bones to the renderer in one call, and no longer keeps a second set of global poses unless `set_bone_global_pose_override()` is used.

### Fixed

- Skeleton3D: `get_bone_global_pose_no_override()` returned an old pose after `get_bone_global_pose()` had been read for the same bone in the same frame.
