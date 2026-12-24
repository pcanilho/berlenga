extends Node3D
# Shared by the docs/bench/phone_* scenes (a copy in each, so every folder runs alone on a phone): the lit stage,
# the stills, the report and the result line that tools/phone_test.sh reads:
#   PHONE_SCENE <name> PASS, FAIL <reasons>, or UNSUPPORTED <why> on a build without PhysX (32-bit phones)
# Stills go to user://<name>_<shot>.png, numbers to user://<name>_report.json. Frames are counted, never seconds:
# run with --fixed-fps 30.

var scene_name := ""
var fails := PackedStringArray()
var report := {}
var cam: Camera3D
var sun: DirectionalLight3D


# False, with the scene ended, on a build without the module, unless the scene has no need of it.
func stage(p_name: String, ground_size := 40.0, needs_physx := true) -> bool:
	scene_name = p_name
	if needs_physx and not ClassDB.class_exists("PhysX"):
		print("PHONE_SCENE %s UNSUPPORTED this build has no PhysX" % scene_name)
		get_tree().quit()
		return false
	seed(1)
	report["physics_engine"] = ProjectSettings.get_setting("physics/3d/physics_engine")
	report["renderer"] = RenderingServer.get_current_rendering_method()
	report["device"] = RenderingServer.get_video_adapter_name()
	report["cpu"] = OS.get_processor_name()
	var we := WorldEnvironment.new()
	we.environment = Environment.new()
	we.environment.background_mode = Environment.BG_COLOR
	we.environment.background_color = Color(0.35, 0.45, 0.6)
	we.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	we.environment.ambient_light_color = Color(0.5, 0.55, 0.6)
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	cam = Camera3D.new()
	add_child(cam)
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	if ground_size > 0.0:
		var ground := StaticBody3D.new()
		var cs := CollisionShape3D.new()
		var box := BoxShape3D.new()
		box.size = Vector3(ground_size, 1, ground_size)
		cs.shape = box
		cs.position.y = -0.5
		ground.add_child(cs)
		ground.add_child(solid(box.size, Color(0.45, 0.42, 0.38), Vector3(0, -0.5, 0)))
		add_child(ground)
	return true


func solid(size: Vector3, color: Color, at := Vector3.ZERO) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = size
	mi.mesh = mesh
	mi.position = at
	mi.material_override = paint(color)
	return mi


func paint(color: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	m.roughness = 0.7
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	return m


# A PhysX node by name, or null and a failure: the scripts must load on a build without the module too.
func make(type: String) -> Object:
	if not ClassDB.class_exists(type):
		check(false, type + " is not in this build")
		return null
	return ClassDB.instantiate(type)


func check(ok: bool, what: String) -> void:
	print("  %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok:
		fails.append(what)


func number(key: String, value: Variant) -> void:
	report[key] = value


# Runs p_frames physics frames and reports the physics step's processor time (ms), its median and the slowest, and the
# frame's and the GPU's median.
# Runs physics ticks and times them: from a frame's first tick to its drawing part, over its ticks. (The engine's
# physics monitor keeps only the worst tick of each second.)
func run(key: String, p_frames: int) -> void:
	var ms := []
	var frame_ms := []
	var gpu_ms := []
	var last := [Time.get_ticks_usec()]
	var viewport := get_viewport().get_viewport_rid()
	var began := [0, 0] # when this frame's first tick began, and its ticks so far
	var tick := func() -> void:
		if began[1] == 0:
			began[0] = Time.get_ticks_usec()
		began[1] += 1
	var draw := func() -> void:
		if began[1] > 0:
			ms.append((Time.get_ticks_usec() - began[0]) / 1000.0 / began[1])
			began[1] = 0
		var now := Time.get_ticks_usec()
		frame_ms.append((now - last[0]) / 1000.0)
		last[0] = now
		gpu_ms.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
	get_tree().physics_frame.connect(tick)
	get_tree().process_frame.connect(draw)
	for i in p_frames:
		await get_tree().physics_frame
	await get_tree().process_frame
	get_tree().physics_frame.disconnect(tick)
	get_tree().process_frame.disconnect(draw)
	ms.sort()
	report[key + "_tick_ms_median"] = snappedf(ms[ms.size() / 2], 0.001)
	report[key + "_tick_ms_worst"] = snappedf(ms[-1], 0.001)
	frame_ms.sort()
	gpu_ms.sort()
	report[key + "_frame_ms_median"] = snappedf(frame_ms[frame_ms.size() / 2], 0.01)
	report[key + "_gpu_ms_median"] = snappedf(gpu_ms[gpu_ms.size() / 2], 0.01)


func shot(p_shot: String) -> Image:
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	image.save_png("user://%s_%s.png" % [scene_name, p_shot])
	return image


# The share of a still's pixels that differ from another's by more than 2 percent.
func changed(a: Image, b: Image) -> float:
	var n := 0
	for y in range(0, a.get_height(), 2):
		for x in range(0, a.get_width(), 2):
			var d := a.get_pixel(x, y) - b.get_pixel(x, y)
			if maxf(absf(d.r), maxf(absf(d.g), absf(d.b))) > 0.02:
				n += 1
	return n * 4.0 / (a.get_width() * a.get_height())


func finish() -> void:
	report["fails"] = fails
	var f := FileAccess.open("user://%s_report.json" % scene_name, FileAccess.WRITE)
	f.store_string(JSON.stringify(report, "\t"))
	f.close()
	print(JSON.stringify(report))
	print("PHONE_SCENE %s %s" % [scene_name, "PASS" if fails.is_empty() else "FAIL " + "; ".join(fails)])
	get_tree().quit(0 if fails.is_empty() else 1)
