extends Node3D
# Smoke shadows bench (docs/ideas/smoke-shadows-six-way.md): a street of buildings with smoke columns rising from
# fires, every column cast as a smoke shadow (GeometryInstance3D.transmittance_shadow_density) and lit with
# SmokeMaterial3D. The setting is read every frame, so one launch times each mode in turn.
#   --shots=a,b,...   one launch, a still and a timing per shot. Each shot is NAME or NAME:setting=value;... with
#                     project settings under rendering/lights_and_shadows/smoke_shadows/ (mode, size, max_distance).
#                     Built-in names: off (mode 0), one (mode 1), fourier (mode 2). Default off,one,fourier,off.
#   --frames=N        warm-up frames before each shot's timing (default 60)
#   --time-frames=N   frames timed per shot (default 300): mean frame time, GPU time and the smoke shadow pass
#   --plumes=N        smoke columns (default 8), --particles=N particles in each (default 400)
#   --mm-plumes=N     extra MultiMesh billboard columns (default 4, 200 billboards each)
#   --density=F       transmittance_shadow_density on every column (default 1.0)
#   --res=WxH         window size (default 1920x1080)
#   --out=path.png    stills as path_<shot>.png
#   --local           the particles in local coordinates: the shadows must match the default's (world coordinates)
#   --moving          the smoke keeps rising. Without it the columns freeze once grown, so every shot sees the same smoke
# Prints SMOKE_SHADOW shot NAME frame F ms cpu C ms gpu G ms pass P ms, one line per shot (cpu: render thread and frame
# setup). Vsync and the frame cap are off. RD_MEMORY_REPORT=N prints the memory report every N frames: use 600 or more
# here, a report every frame is some 70 console lines a frame and lands in the frame time.

var kv := {}
var cam: Camera3D
var emitters: Array[GPUParticles3D] = []

const MODES := {"off": 0, "one": 1, "fourier": 2}


func _six_way_sheet(right_top_back: bool) -> ImageTexture:
	# A soft puff lit from each axis: right/top/back + alpha in one map, left/bottom/front in the other.
	var n := 128
	var img := Image.create(n, n, false, Image.FORMAT_RGBA8)
	var dirs: Array
	if right_top_back:
		dirs = [Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, -1)]
	else:
		dirs = [Vector3(-1, 0, 0), Vector3(0, -1, 0), Vector3(0, 0, 1)]
	for y in n:
		for x in n:
			var px := (x + 0.5) / n * 2.0 - 1.0
			var py := 1.0 - (y + 0.5) / n * 2.0
			var r2 := px * px + py * py
			var cover := clampf(1.0 - r2, 0.0, 1.0)
			var nrm := Vector3(px, py, sqrt(maxf(1.0 - r2, 0.0)))
			var c := Color(0, 0, 0, 0)
			for k in 3:
				c[k] = clampf(0.15 + 0.85 * nrm.dot(dirs[k]), 0.0, 1.0) * cover
			c.a = cover * cover if right_top_back else 0.0
			img.set_pixel(x, y, c)
	return ImageTexture.create_from_image(img)


func _box(size: Vector3, pos: Vector3, color: Color) -> void:
	var m := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = size
	m.mesh = b
	m.position = pos
	var mat := StandardMaterial3D.new()
	mat.albedo_color = color
	mat.roughness = 0.9
	m.material_override = mat
	add_child(m)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var p: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		kv[p[0]] = p[1] if p.size() > 1 else "1"
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	Engine.max_fps = 0
	var res: PackedStringArray = String(kv.get("res", "1920x1080")).split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))

	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation_degrees = Vector3(-35, 60, 0)
	add_child(sun)

	_box(Vector3(80, 0.2, 80), Vector3(0, -0.1, 0), Color(0.45, 0.43, 0.4))
	var rng := RandomNumberGenerator.new()
	rng.seed = 3
	for side in [-1, 1]:
		for i in 8:
			var h := rng.randf_range(4.0, 9.0)
			_box(Vector3(6, h, 5), Vector3(-24 + i * 7, h * 0.5, side * 8), Color(0.62, 0.58, 0.52))

	var sm := SmokeMaterial3D.new()
	sm.lightmap_a = _six_way_sheet(true)
	sm.lightmap_b = _six_way_sheet(false)
	sm.albedo = Color(0.85, 0.85, 0.85, 1.0)
	var quad := QuadMesh.new()
	quad.size = Vector2(1.5, 1.5)
	quad.material = sm
	var density := float(kv.get("density", "1.0"))

	var plumes := int(kv.get("plumes", "8"))
	for i in plumes:
		var gp := GPUParticles3D.new()
		gp.amount = int(kv.get("particles", "400"))
		gp.lifetime = 6.0
		gp.use_fixed_seed = true
		gp.seed = 11 + i
		gp.preprocess = 6.0
		gp.local_coords = kv.has("local")
		gp.visibility_aabb = AABB(Vector3(-8, -1, -8), Vector3(16, 30, 16))
		gp.position = Vector3(-21 + i * (42.0 / maxf(plumes - 1, 1)), 0.3, rng.randf_range(-3, 3))
		gp.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		gp.transmittance_shadow_density = density
		var ppm := ParticleProcessMaterial.new()
		ppm.direction = Vector3(0.3, 1, 0)
		ppm.spread = 12.0
		ppm.initial_velocity_min = 1.5
		ppm.initial_velocity_max = 2.5
		ppm.gravity = Vector3(0.6, 0.4, 0)
		ppm.scale_min = 1.0
		ppm.scale_max = 3.0
		ppm.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_SPHERE
		ppm.emission_sphere_radius = 0.8
		gp.process_material = ppm
		gp.draw_pass_1 = quad
		add_child(gp)
		emitters.append(gp)

	for i in int(kv.get("mm-plumes", "4")):
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_colors = true
		mm.mesh = quad
		mm.instance_count = 200
		for k in mm.instance_count:
			var h := rng.randf() * 10.0
			var s := 1.0 + h * 0.3
			var p := Vector3(rng.randfn(0.0, 0.5 + h * 0.15) + h * 0.4, 0.8 + h, rng.randfn(0.0, 0.5 + h * 0.15))
			mm.set_instance_transform(k, Transform3D(Basis().scaled(Vector3(s, s, s)), p))
			mm.set_instance_color(k, Color(1, 1, 1, 0.5))
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		mmi.position = Vector3(-18 + i * 12, 0, rng.randf_range(-4, 4))
		mmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mmi.transmittance_shadow_density = density
		add_child(mmi)

	cam = Camera3D.new()
	cam.position = Vector3(-34, 12, 2)
	add_child(cam)
	cam.look_at(Vector3(0, 2, 0))
	_run.call_deferred()


func _run() -> void:
	var shots := String(kv.get("shots", "off,one,fourier,off")).split(",")
	var frames := int(kv.get("frames", "60"))
	var time_frames := int(kv.get("time-frames", "300"))
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	var base := "rendering/lights_and_shadows/smoke_shadows/"
	var defaults := {}
	for key in ["mode", "size", "max_distance"]:
		defaults[key] = ProjectSettings.get_setting(base + key)
	for f in 4:
		await RenderingServer.frame_post_draw # the preprocess grows the columns in the first drawn frames
	if not kv.has("moving"):
		for gp in emitters:
			gp.speed_scale = 0.0
	for shot in shots:
		var parts := shot.split(":", true, 1)
		var shot_name := parts[0]
		for key in defaults:
			ProjectSettings.set_setting(base + key, defaults[key])
		ProjectSettings.set_setting(base + "mode", MODES.get(shot_name.get_slice("_", 0), 0))
		if parts.size() > 1:
			for kvp in parts[1].split(";"):
				var nv := kvp.split("=")
				ProjectSettings.set_setting(base + nv[0], str_to_var(nv[1]))
		for f in frames:
			await RenderingServer.frame_post_draw
		var t0 := Time.get_ticks_usec()
		var gpu := 0.0
		var cpu := 0.0
		var pass_ms := 0.0
		for f in time_frames:
			await RenderingServer.frame_post_draw
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(vp)
			cpu += RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu()
			pass_ms += _pass_ms()
		var n := maxf(time_frames, 1)
		print("SMOKE_SHADOW shot %s frame %.3f ms cpu %.3f ms gpu %.3f ms pass %.3f ms" % [shot_name, (Time.get_ticks_usec() - t0) / 1000.0 / n, cpu / n, gpu / n, pass_ms / n])
		if kv.has("out"):
			var path := String(kv["out"]).get_basename() + "_" + shot_name + ".png"
			var err := get_viewport().get_texture().get_image().save_png(path)
			print("SMOKE_SHADOW saved ", path) if err == OK else printerr("SMOKE_SHADOW could not save ", path)
	get_tree().quit()


# The smoke shadow pass's GPU time from its timestamps (effects/smoke_shadow.cpp), 0 when the pass did not run.
func _pass_ms() -> float:
	var rd := RenderingServer.get_rendering_device()
	if rd == null:
		return 0.0
	var begin := -1.0
	for i in rd.get_captured_timestamps_count():
		var tn := rd.get_captured_timestamp_name(i)
		if tn == "Smoke Shadow Begin":
			begin = rd.get_captured_timestamp_gpu_time(i)
		elif tn == "Smoke Shadow End" and begin >= 0.0:
			return (rd.get_captured_timestamp_gpu_time(i) - begin) / 1.0e6
	return 0.0
