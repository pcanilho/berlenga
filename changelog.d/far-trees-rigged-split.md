### Changed
- Path tracing with `rendering/pathtracing/mesh_lod`: a MultiMesh of wind-rigged trees (MultiMesh instance bones, such as TreeWind3D's) is captured tree by tree. Each tree keeps its sway until it rests by the same tests as plant parts (out of view with its shadow out of view, past the capture budget's distance, or its `vertex_motion_bound` under the on-screen tolerance); resting trees trace rigid in their bind pose.
- The vertex capture budget counts a rigged tree as one copy instead of one per bone, and no longer flips captures on and off at its edge.

### Fixed
- Path tracing: a captured plant MultiMesh whose kept records changed dropped out of the traced scene for a frame or two.
