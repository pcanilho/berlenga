### Changed
- Mobile renderer: material bakes, collider height maps and SDFGI's voxels share one instance buffer a frame. A virtual textured ground held about 450 MB of video memory in copies of it from its first frame on.
