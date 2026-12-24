---
title: "Quality and performance"
weight: 104
group: "Large worlds"
summary: "Quality levels, background shader compiles, long stills and engine fixes."
aliases: ["/features/other/"]
---

- Cached shadows, time-sliced reflection probes; `is_pathtracing_ready()`, `get_rendering_not_ready_reasons()` (mesh cluster builds included, so captures can wait for them), video memory queries, per-frame counters of what each speed-up did (`RenderingServer.get_perf_feature_counters()`); leak, crash and device-fault fixes.
- **Quality levels** (`rendering/quality/level`, `RenderingQuality`): one Low, Medium, High and Ultra ladder, with per-group overrides for textures, geometry, shadows, path tracing and reflections.
- **First-run quality pick** (`rendering/quality/auto_detect`, `QualityBenchmark`): a timed fly-through picks the highest level that holds the frame rate, on a first run and after a graphics card change, never over the player's own choice.
- **Shaders compile in the background** (`rendering/pathtracing/async_shader_compilation`): path tracing draws a surface with the default material while its own shader compiles, instead of leaving it out.
- **Fewer shader compiles** (`rendering/shader_compiler/share_identical_compiles`, `early_variant_groups`): identical shader code compiles once, and motion-vector variants start compiling as soon as TAA or a temporal upscaler turns on.
- **Long stills in bands** (`rendering/pathtracing/max_samples_per_dispatch`): high-sample path traced stills trace in short bands, so the GPU never times out.
- **Boot splash** (`application/boot_splash/show_progress`): the splash keeps drawing while the main scene loads on a thread, with a progress line and phase label through warm-up, and hands over to the game's own loading screen.
- **Texture mip and mirror guide views** (`Environment.RT_DEBUG_TEXTURE_MIP`, `RT_DEBUG_MIRROR_GUIDES`): path tracing debug views of the mip level each surface samples, and of the guides Ray Reconstruction gets on mirrors.
- **Phone haptics** (`Haptics`, `HapticPattern`, `input_devices/haptics/*`): crisp taps, presets, patterns and Apple `.ahap` files on iOS and Android, each played in the richest form the phone supports, with an enable switch, master strength and a rate limit.
- **Phone audio sessions** (`AudioSession`, `audio/general/android/session_category`): the audio category can change at runtime, calls and other apps interrupt cleanly, headphone and Bluetooth changes are reported, and the game's music bus goes quiet while the player's own music plays.
- **Dynamic resolution** (`rendering/scaling_3d/dynamic_resolution`; `dynamic_resolution_target_fps`, `dynamic_resolution_min_scale`, `dynamic_resolution_headroom`): under DLSS, the render size follows a frame-rate target, for path tracing and raster alike, including the ray-traced GI tier, SDFGI, VoxelGI and the software rasterizer.
- **Compressed scans** (`rendering/textures/scans/compress`): scanned ground, stone and bark textures loaded at run time take a quarter of their uncompressed memory, BC7 and BC5 on desktop GPUs and ASTC and EAC on phones, compressed once and kept in the world cache.
- **Wavefront path tracing** (`rendering/pathtracing/path_core`): bounces can run as a wavefront, hits sorted by material and each material shaded by its own compute kernel, for the same image. The path core runs the frame in pools of rows, so its path state stays small.
- **Fewer GPU switches** (`rendering/rendering_device/engine_order`): the render graph orders each frame's independent work so it switches between copy, draw and compute as few times as it can; frames are unchanged.
- **Thermal state** (`OS.get_thermal_state()`, `get_thermal_headroom()`, `thermal_state_changed`): how hot the device runs, from Android's thermal status and headroom or Apple's thermal state.
- **Thermal quality steps** (`rendering/quality/thermal/enabled`, off by default; `RenderingQuality.get_thermal_step()`): a hot device lowers dynamic resolution's largest scale first, then caps the frame rate.
- **Dynamic resolution on Mobile** (`rendering/scaling_3d/dynamic_resolution`): under FSR 1 or GSR 1, the Mobile renderer moves its render size to the frame-rate target without reallocating its buffers, also with MSAA, glow, FXAA, SMAA, depth of field, bounced light, VR and shaders that read the screen. A compositor effect says it can follow with `CompositorEffect.supports_dynamic_resolution`; a headset's own shading rates (`Viewport.VRS_XR`) hold it at full size.
- **Adaptive shading rate** (`rendering/vrs/mode` = Adaptive, off by default; `adaptive_sensitivity`): on Forward+, flat, low-contrast parts of the image are shaded at a coarser rate, and detailed parts and cut-out materials at the full rate.
- **GSR 1 upscaling** (`Viewport.SCALING_3D_MODE_GSR`; `rendering/scaling_3d/gsr_edge_direction`): a spatial upscaler in one fragment pass.
- **FSR 1 on Mobile** (`Viewport.SCALING_3D_MODE_FSR`): the Mobile renderer upscales with FSR 1, as Forward+ does.
- **Phone quality rows** (`rendering/quality/level`): under the Mobile renderer, the quality ladder also sets the texture budget, sun shadow atlas, fog grid and SDFGI cascades.
- **Shared 2D shapes** (`rendering/2d/batching/shared_polygon_buffers`): 2D polygons, circles and lines share a few large buffers, so shapes redrawn every frame make none of their own.
- **Pipeline list** (`rendering/pathtracing/precompile/project_list`; `--record-pathtracing-pipelines`): a project records its path tracing pipelines and ships them, so a first launch builds them behind the loading screen; one list serves any GPU.
- **Pipeline cache by shader** (`rendering/rendering_device/pipeline_cache/max_size_mb`): each shader has its own cache file, shared by every engine build that uses it unchanged, and when the cache is full those unused the longest make room.
- **Video memory by size** (`rendering/rendering_device/vulkan/memory_by_size`, `memory_priorities`): on Vulkan, large buffers and textures have memory of their own, given back once freed, and ray tracing structures and render targets are the last to leave video memory when it runs short.
- **Active particles** (`GPUParticles3D.active_amount`): only the first particles of a system are simulated, drawn and traced, a number that can change at any time without a restart; rain and snow follow what falls.
- **Motion of rewritten meshes** (`ArrayMesh.surface_update_vertex_region()`): cloth, soft bodies and other meshes the CPU moves have motion vectors, in Forward+ and path tracing.
- **Reflection probes by face** (`rendering/reflections/reflection_probes/no_depth_prepass_max_size`, `update_always_faces_per_frame`): on Forward+, small probe faces record each solid object once, and faces updated a few a frame are shared out evenly.
- **Cached particle height fields** (`rendering/particles/cache_heightfield_colliders`): rain and other particles that collide with roofs and cars keep what stands still and redraw only what moves.
- **Leaner plant draws** (`rendering/gpu_driven/instance_state_specialization`, `motion_specialization`): on Forward+, plants whose wind is already worked out draw without the per-vertex wind code, with the same image.
- **Motion vectors in the colour pass** (`rendering/gpu_driven/color_pass_motion_vectors`): on Forward+, plants write their motion vectors only where they show, and the depth prepass works out their wind once.
