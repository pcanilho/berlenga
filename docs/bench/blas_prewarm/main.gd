# BLAS prewarm and streaming-cell partitions bench (docs/ideas/open-world-geometry.md item 6): a row of HLOD-style
# cells, each a stand-in box (visibility_range_begin) over unique originals (visibility_parent = the box), path traced
# while the camera flies along the row. Without prewarm every original builds its BLAS on the frame its cell switches;
# with it the builds spread over the frames before. A/B through override.cfg:
#   [rendering]
#   pathtracing/blas_prewarm_margin=0.0
#
# Arguments (after --):
#   --cells=N         cells (default 8), --originals=N a cell (default 24), --segments=N sphere segments (default 96)
#   --switch=M        the stand-ins' visibility_range_begin (default 60 m); cells every 80 m
#   --frames=N        frames of the flight (default 240), 1 m a frame
#   --streaming-cells every cell's originals in a streaming cell of their own (RenderingServer.instance_set_streaming_cell)
#   --flag            flag each cell's originals with instance_set_rt_prewarm while its stand-in shows
#   --trace           print each frame that built BLASes
#   --out=PATH        still at the end (default user://prewarm.png)
# Prints BLAS_PREWARM_BENCH frames=.. built_max=.. built_total=.. cpu_max_ms=.. cpu_ms=.. gpu_max_ms=.. gpu_ms=..
#   switches=.. gpu_switch_max_ms=.. gpu_switch_ms=.. gpu_other_max_ms=.. (the switch frames and the 4 after them, where
#   measured GPU times of the switch land, against the rest of the run: the run's max mostly comes from elsewhere)
extends Node3D

var _args := {}
var _vp: RID
var _cells: Array = [] # [stand-in, [originals]]

func _arg(name: String, fallback: String = "") -> String:
	return _args.get(name, fallback)

func _unique_rock(rng: RandomNumberGenerator, segments: int) -> ArrayMesh:
	var sphere := SphereMesh.new()
	sphere.radial_segments = segments
	sphere.rings = segments / 2
	sphere.radius = rng.randf_range(0.6, 1.2)
	sphere.height = sphere.radius * 2.0 * rng.randf_range(0.6, 1.0)
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, sphere.get_mesh_arrays())
	return mesh

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var cells := int(_arg("cells", "8"))
	var originals := int(_arg("originals", "24"))
	var segments := int(_arg("segments", "96"))
	var switch_m := float(_arg("switch", "60"))
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.5, 0.46, 0.4)
	var box_mat := StandardMaterial3D.new()
	box_mat.albedo_color = Color(0.45, 0.42, 0.38)
	for c in cells:
		var centre := Vector3(0, 0, -40.0 - 80.0 * c)
		var stand_in := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(16, 2, 16)
		stand_in.mesh = bm
		stand_in.material_override = box_mat
		stand_in.position = centre + Vector3(0, 1, 0)
		stand_in.visibility_range_begin = switch_m
		add_child(stand_in)
		var list: Array = []
		for i in originals:
			var mi := MeshInstance3D.new()
			mi.mesh = _unique_rock(rng, segments)
			mi.material_override = mat
			mi.position = centre + Vector3(rng.randf_range(-8, 8), 1, rng.randf_range(-8, 8))
			add_child(mi)
			mi.visibility_parent = mi.get_path_to(stand_in)
			if _args.has("streaming-cells"):
				RenderingServer.instance_set_streaming_cell(mi.get_instance(), c)
			list.append(mi)
		_cells.append([stand_in, list])
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(200, 80.0 * cells + 200)
	ground.mesh = pm
	ground.position = Vector3(0, 0, -40.0 * cells)
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 6, 60)
	cam.rotation_degrees = Vector3(-8, 0, 0)
	cam.far = 2000.0
	add_child(cam)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.45, 0.55, 0.75)
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 1
	env.pathtracing_max_bounces = 1
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	_vp = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(_vp, true)
	for f in 30:
		await get_tree().process_frame
	var frames := int(_arg("frames", "240"))
	var built_max := 0
	var built_total := 0
	var cpu_max := 0.0
	var gpu_max := 0.0
	var cpu := 0.0
	var gpu := 0.0
	# Per-frame GPU times and the frames where a cell switches to its originals: the peak that matters is the switch's,
	# and measured times arrive a few frames late (timestamp queries are read back frames later), so a window follows it.
	var gpu_frames := PackedFloat32Array()
	var switch_frames := PackedInt32Array()
	var shown := 0
	for f in frames:
		cam.position.z -= 1.0
		var now_shown := 0
		for cell in _cells:
			if cam.position.distance_to(cell[0].position) < switch_m:
				now_shown += 1
		if now_shown != shown:
			switch_frames.append(f)
			shown = now_shown
		if _args.has("flag"):
			for cell in _cells:
				# A streamer's view: the cell is loaded and its stand-in still shows, within twice the switch.
				var d: float = cam.position.distance_to(cell[0].position)
				for mi in cell[1]:
					RenderingServer.instance_set_rt_prewarm(mi.get_instance(), d > switch_m and d < switch_m * 2.0)
		await get_tree().process_frame
		var built := RenderingServer.viewport_get_render_info(_vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_RT_TRIANGLES_BUILT)
		built_max = maxi(built_max, built)
		if _args.has("trace") and built > 0:
			print("BLAS_PREWARM_FRAME f=%d z=%.0f built=%d" % [f, cam.position.z, built])
		built_total += built
		var c := RenderingServer.viewport_get_measured_render_time_cpu(_vp)
		var g := RenderingServer.viewport_get_measured_render_time_gpu(_vp)
		cpu += c
		gpu += g
		cpu_max = maxf(cpu_max, c)
		gpu_max = maxf(gpu_max, g)
		gpu_frames.append(g)
	var out := _arg("out", "user://prewarm.png")
	get_viewport().get_texture().get_image().save_png(out)
	# Switch windows: frames f..f+4 of each switch. Elsewhere: every other frame (trace-origin shifts, noise).
	const WINDOW := 5
	var in_window := PackedByteArray()
	in_window.resize(frames)
	for sf in switch_frames:
		for k in WINDOW:
			if sf + k < frames:
				in_window[sf + k] = 1
	var switch_max := 0.0
	var switch_sum := 0.0
	var switch_n := 0
	var other_max := 0.0
	for i in frames:
		if in_window[i]:
			switch_max = maxf(switch_max, gpu_frames[i])
			switch_sum += gpu_frames[i]
			switch_n += 1
		else:
			other_max = maxf(other_max, gpu_frames[i])
	print("BLAS_PREWARM_BENCH frames=%d built_max=%d built_total=%d cpu_max_ms=%.3f cpu_ms=%.3f gpu_max_ms=%.3f gpu_ms=%.3f switches=%d gpu_switch_max_ms=%.3f gpu_switch_ms=%.3f gpu_other_max_ms=%.3f out=%s" % [frames, built_max, built_total, cpu_max, cpu / frames, gpu_max, gpu / frames, switch_frames.size(), switch_max, switch_sum / maxi(switch_n, 1), other_max, out])
	get_tree().quit()
