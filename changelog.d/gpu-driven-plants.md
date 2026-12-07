### Added
- GPU-driven plant rendering: wind and plant state evaluated once per instance per frame in compute (`rendering/gpu_driven/instance_state`) (#441).
- GPU culling of MultiMesh instances into indirect draws: per-instance frustum, depth-pyramid occlusion, LOD bands and visibility ranges with a dithered crossfade (`rendering/gpu_driven/multimesh_culling`, `occlusion_culling`, `multimesh_lod`, `multimesh_visibility_range`) (#441).
- Cluster culling and a cluster LOD hierarchy for large meshes (`rendering/gpu_driven/cluster_culling`, `cluster_lod`) (#441).
- Two-phase occlusion for the depth prepass and colour-pass occlusion (`rendering/gpu_driven/prepass_occlusion`, `color_pass_occlusion`) (#441).
- Directional shadow casters culled on the GPU to what the camera can see receive their shadow (`rendering/gpu_driven/shadow_receiver_mask`) (#441).
- Grass and plants declare how far the wind can move them, so cached sun shadow cascades keep swaying vegetation whose motion they cannot resolve; trampling and other presses redraw only what they bend (#441).
- GrassField3D blades draw into the sun's shadow cascades with fewer rows where a cascade's texel cannot show the difference, about half the shadow triangles in a meadow (`shadow_lods`) (#441).
- PlantGenerator builds a static stand-in for each plant with leaf cards (a quarter of the leaves, grown to keep their area) for the path tracer's wide secondary rays (`ray_proxies`) (#441).

### Changed
- GrassField3D: tiles build their candidate blades about three times faster on the main thread, with the same blades (#441).
