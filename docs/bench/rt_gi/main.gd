extends Node3D
# Ray-traced GI tier bench (docs/ideas/raster-selective-rt-tier.md): a sunlit room with one open wall and coloured
# side walls, a box and a pillar, open ground and sky outside. The light raster gets most wrong is here: sky ambient
# leaking into the room, and the coloured bounce of the sunlit floor patch.
#   --shots=a,b,...   one launch, a still per shot. Each shot is raster, tier or pt, optionally NAME:setting=value;...
#                     (project settings under rendering/, e.g. tier:raytraced_gi/resolution=0). Default raster,tier,pt.
#   --frames=N        frames before each still (default 48; the tier's history is 32 frames)
#   --pt-spp=N        samples a pixel for the pt reference (default 256), no denoiser, radiance cache off
#   --pt-frames=N     frames the pt shot renders once ready (default 2)
#   --wait-max=S      longest wait for pipelines and hit groups to compile (default 900 s; lavapipe is slow)
#   --out=path.png    stills as path_<shot>.png
#   --res=WxH         window size (default 640x360)
#   --pan             the camera turns slowly (temporal stability); without it the camera is still
#   --time-frames=N   mean frame time of N frames per shot (GPU and the RTGI timestamps), after the warm-up frames
#   --floor-rough=R   the room floor's roughness (default 0.9; 0.15 for a polished floor, the reflections' test)
#   --no-sun          the sun off (sky light alone: tells the indirect light apart from direct-light differences)
#   --metal-box       the box a polished metal (roughness 0.05, metallic 1): sharp reflections
#   --dlss=S          DLSS upscaling from S of the output (NVIDIA only)
#   --dynres=FPS      dynamic resolution towards FPS under DLSS (docs/ideas/dynamic-resolution.md; needs --dlss)
# Run with --fixed-fps 30. Judge with tools/rt_gi_psnr.py (PSNR of raster and tier against pt, whole frame and the
# room interior).

var kv := {}
var cam: Camera3D
var env: Environment
var frame := 0
var pan := false


func _box(size: Vector3, pos: Vector3, color: Color, rough := 0.9, metal := 0.0) -> void:
	var m := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = size
	m.mesh = b
	m.position = pos
	var mat := StandardMaterial3D.new()
	mat.albedo_color = color
	mat.roughness = rough
	mat.metallic = metal
	m.material_override = mat
	add_child(m)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var p: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		kv[p[0]] = p[1] if p.size() > 1 else "1"
	var res: PackedStringArray = String(kv.get("res", "640x360")).split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))
	pan = kv.has("pan")
	if kv.has("dlss"):
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		get_viewport().scaling_3d_scale = float(kv["dlss"])
	if kv.has("dynres"):
		ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution", true)
		ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution_target_fps", float(kv["dynres"]))

	env = Environment.new()
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.pathtracing_denoiser = RenderingServer.PT_DENOISER_NONE
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, -150, 0)
	sun.light_energy = 0.0 if kv.has("no-sun") else 1.5
	sun.shadow_enabled = true
	add_child(sun)

	# Ground outside.
	_box(Vector3(80, 0.2, 80), Vector3(0, -0.1, 0), Color(0.45, 0.42, 0.36))
	# The room: 6 x 3 x 6 m, open on +z, a red wall on -x, a green wall on +x, white back wall and ceiling.
	_box(Vector3(6.4, 0.2, 6.2), Vector3(0, 0.1, -3.0), Color(0.75, 0.73, 0.70), float(kv.get("floor-rough", "0.9")))
	_box(Vector3(6.4, 0.2, 6.2), Vector3(0, 3.3, -3.0), Color(0.8, 0.8, 0.8))
	_box(Vector3(6.4, 3.2, 0.2), Vector3(0, 1.7, -6.1), Color(0.8, 0.8, 0.8))
	_box(Vector3(0.2, 3.2, 6.2), Vector3(-3.1, 1.7, -3.0), Color(0.75, 0.12, 0.10))
	_box(Vector3(0.2, 3.2, 6.2), Vector3(3.1, 1.7, -3.0), Color(0.12, 0.6, 0.15))
	# A lintel over the opening, so the sun enters as a patch on the floor.
	_box(Vector3(6.4, 1.2, 0.2), Vector3(0, 2.8, 0.1), Color(0.8, 0.8, 0.8))
	# Furniture.
	if kv.has("metal-box"):
		_box(Vector3(1.0, 1.0, 1.0), Vector3(-1.2, 0.7, -3.8), Color(0.9, 0.85, 0.8), 0.05, 1.0)
	else:
		_box(Vector3(1.0, 1.0, 1.0), Vector3(-1.2, 0.7, -3.8), Color(0.85, 0.85, 0.85))
	_box(Vector3(0.4, 3.0, 0.4), Vector3(1.4, 1.7, -4.5), Color(0.3, 0.35, 0.6))

	cam = Camera3D.new()
	cam.fov = 70.0
	add_child(cam)
	cam.make_current()
	_place_camera()

	var shots: PackedStringArray = String(kv.get("shots", "raster,tier,pt")).split(",", false)
	var frames := int(kv.get("frames", "48"))
	var time_frames := int(kv.get("time-frames", "0"))
	var out := String(kv.get("out", ""))
	var pt_spp := int(kv.get("pt-spp", "256"))
	var pt_frames := int(kv.get("pt-frames", "2"))
	for shot in shots:
		var parts := shot.split(":", true, 1)
		var shot_name := parts[0]
		var mode := shot_name.split("_")[0]
		var changed := {}
		ProjectSettings.set_setting("rendering/raytraced_gi/enabled", mode == "tier")
		env.pathtracing_enabled = mode == "pt"
		env.pathtracing_samples_per_pixel = pt_spp if mode == "pt" else 1
		ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", mode != "pt")
		if parts.size() > 1:
			for kvs in parts[1].split(";", false):
				var nv := kvs.split("=")
				var key := "rendering/" + nv[0]
				changed[key] = ProjectSettings.get_setting(key)
				ProjectSettings.set_setting(key, str_to_var(nv[1]))
		ProjectSettings.settings_changed.emit()
		frame = 0
		if mode != "raster":
			await _wait_ready(shot_name)
			frame = 0 # --pan: every launch reaches the still at the same camera angle, however long the wait
		for f in (pt_frames if mode == "pt" else frames):
			await get_tree().process_frame
		if time_frames > 0:
			var vp := get_viewport().get_viewport_rid()
			RenderingServer.viewport_set_measure_render_time(vp, true)
			var t0 := Time.get_ticks_usec()
			var gpu := 0.0
			for f in time_frames:
				await get_tree().process_frame
				gpu += RenderingServer.viewport_get_measured_render_time_gpu(vp)
			print("RT_GI shot %s frame %.3f ms gpu %.3f ms" % [shot_name, (Time.get_ticks_usec() - t0) / 1000.0 / time_frames, gpu / time_frames])
			_print_rtgi_timestamps(shot_name)
		if not out.is_empty():
			await RenderingServer.frame_post_draw
			var path := out.get_basename() + "_" + shot_name + ".png"
			get_viewport().get_texture().get_image().save_png(path)
			print("RT_GI saved ", path)
		for key in changed:
			ProjectSettings.set_setting(key, changed[key])
	get_tree().quit()


# Ready: no pipeline or hit group compiling, no surface pending, for READY_CLEAR_FRAMES frames in a row (as the
# how-to templates' _pt_ready(), which waits two frames first). One clear frame is not enough: a traced frame can
# start another variant once the first is built (the automatic inline shadow rays pick theirs after the first frame
# has counted the traced custom materials), and on a cold cache that variant took 5.3 s on the 4090 (22 Dec), longer
# than the shot's frames, so the tier still showed the raster ambient light.
const READY_CLEAR_FRAMES := 8

func _wait_ready(p_shot: String) -> void:
	var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
	var start := Time.get_ticks_msec()
	var limit := float(kv.get("wait-max", "900")) * 1000.0
	var n := 0
	var clear := 0
	while n < 2 or (clear < READY_CLEAR_FRAMES and Time.get_ticks_msec() - start < limit):
		await RenderingServer.frame_post_draw
		n += 1
		clear = clear + 1 if (int(RenderingServer.get_rendering_not_ready_reasons()) & mask) == 0 else 0
	print("RT_GI shot %s ready after %d frames, %.1f s" % [p_shot, n, (Time.get_ticks_msec() - start) / 1000.0])


# The tier's own GPU timestamps (render_forward_clustered_pt.cpp): build, gather, temporal, spatial, resolve.
func _print_rtgi_timestamps(p_shot: String) -> void:
	var rd := RenderingServer.get_rendering_device()
	if rd == null:
		return
	var last := -1.0
	var line := ""
	for i in rd.get_captured_timestamps_count():
		var n := rd.get_captured_timestamp_name(i)
		if not n.begins_with("RTGI"):
			continue
		var t := rd.get_captured_timestamp_gpu_time(i) / 1.0e6
		if last >= 0.0:
			line += " %s %.3f" % [n.trim_prefix("RTGI "), t - last]
		last = t
	if not line.is_empty():
		print("RT_GI_PASSES shot %s%s" % [p_shot, line])


func _place_camera() -> void:
	var a := frame * 0.01 if pan else 0.0
	cam.position = Vector3(2.2 + sin(a) * 0.5, 1.6, -0.6)
	cam.look_at(Vector3(-1.5 + sin(a), 0.9, -4.5))


func _process(_delta: float) -> void:
	frame += 1
	_place_camera()
