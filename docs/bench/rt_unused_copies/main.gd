extends SceneTree
# Unused MultiMesh copies under the ray traced GI tier. A pool of copies hides the ones it does not use by a zero basis,
# often parked far away (VegetationField3D's draw blocks do). Raster draws nothing of them and rays must not meet them:
# in the ray tracing scene they stretched its bounds over the parking place, and each ray then walked most of the scene.
#   berlenga --path docs/bench/rt_unused_copies --script main.gd [-- --merged] [--frames=N] [--stills=DIR]
# Prints each case's GPU time, the instances the rays could reach and how far its picture is from the first case's (no
# unused copies). Exits with 1 when a case takes over 1.3 times as long as the first (only read on a real GPU: lavapipe
# keeps the unused copies, whose absence it mishandles), or its picture differs.
# --merged traces each MultiMesh as one structure (MultiMesh.rt_merged) in place of one instance a copy.

const FIELDS := 49
const COPIES := 64
const UNUSED := 96

var fields: Array[MultiMeshInstance3D] = []

func arg(p_name: String, p_default: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a == "--" + p_name:
			return "1"
		if a.begins_with("--%s=" % p_name):
			return a.get_slice("=", 1)
	return p_default

func fill(p_mesh: Mesh, p_unused: int, p_parked: Vector3) -> void:
	for f in fields:
		f.queue_free()
	fields.clear()
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in FIELDS:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = p_mesh
		mm.rt_merged = arg("merged", "") != ""
		mm.instance_count = COPIES + p_unused
		for c in COPIES:
			var basis := Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.6, 1.2))
			mm.set_instance_transform(c, Transform3D(basis, Vector3(rng.randf_range(-2, 2), 0.0, rng.randf_range(-2, 2))))
		for c in p_unused:
			mm.set_instance_transform(COPIES + c, Transform3D(Basis.from_scale(Vector3.ZERO), p_parked))
		mm.custom_aabb = AABB(Vector3(-3, 0, -3), Vector3(6, 3, 6))
		var field := MultiMeshInstance3D.new()
		field.multimesh = mm
		field.position = Vector3((i % 7) * 4.0 - 12.0, 0.0, -floorf(i / 7.0) * 4.0)
		get_root().add_child(field)
		fields.push_back(field)

func _initialize() -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = ProceduralSkyMaterial.new()
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	var holder := WorldEnvironment.new()
	holder.environment = environment
	get_root().add_child(holder)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	get_root().add_child(sun)
	var ground := MeshInstance3D.new()
	ground.mesh = PlaneMesh.new()
	ground.mesh.size = Vector2(80, 80)
	get_root().add_child(ground)
	var plant := SphereMesh.new()
	plant.radius = 0.15
	plant.height = 1.6
	plant.radial_segments = 16
	plant.rings = 8
	var green := StandardMaterial3D.new()
	green.albedo_color = Color(0.15, 0.4, 0.1)
	plant.material = green
	var camera := Camera3D.new()
	get_root().add_child(camera)
	camera.position = Vector3(0, 1.7, 4.0)
	camera.make_current()
	RenderingServer.viewport_set_measure_render_time(get_root().get_viewport_rid(), true)

	var frames := int(arg("frames", "40"))
	var first_ms := 0.0
	var first: Image
	var failed := false
	var timed := not RenderingServer.get_video_adapter_name().begins_with("llvmpipe")
	var cases := [["none", 0, Vector3()], ["in place", UNUSED, Vector3(0, 0.5, 0)], ["parked 10,000 km away", UNUSED, Vector3(1e7, -1e7, 1e7)]]
	for case in cases:
		fill(plant, case[1], case[2])
		var ready := 0
		while ready < frames:
			await process_frame
			ready = ready + 1 if RenderingServer.is_pathtracing_ready() else 0
		var times: Array[float] = []
		for i in 9:
			await process_frame
			times.push_back(RenderingServer.viewport_get_measured_render_time_gpu(get_root().get_viewport_rid()))
		times.sort()
		var image := get_root().get_texture().get_image()
		if arg("stills", "") != "":
			image.save_png("%s/unused_%s.png" % [arg("stills", ""), String(case[0]).get_slice(" ", 0)])
		if first == null:
			first = image
			first_ms = times[4]
		var metrics: Dictionary = image.compute_image_metrics(first, false)
		var slow := times[4] / first_ms
		failed = failed or (timed and slow > 1.3) or metrics["mean"] > 1.0
		print("UNUSED_COPIES %s: GPU %.1f ms (%.2fx), traced instances %d, mean difference %.3f of 255" % [case[0], times[4], slow,
				RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME), metrics["mean"]])
	RenderingServer.get_perf_feature_counters() # Asks for the GPU's own counts, back a few frames later.
	for i in 4:
		await process_frame
	var blocks: int = RenderingServer.get_perf_feature_counters().get("rt_gi_blocks", 0)
	print("UNUSED_COPIES the tier lit %d blocks" % blocks)
	quit(1 if failed or blocks == 0 else 0)
