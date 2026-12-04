extends Node3D
# First-run quality pick (docs/ideas/quality-and-budgets.md). A fog-lit row of shadowed lights and blocks, flown
# along a short path once per level by QualityBenchmark.
#
# godot --path docs/bench/quality_auto --rendering-driver vulkan -- [options]
#   --forget        RenderingQuality.forget_choice() first (as a first run)
#   --hand=N        choose level N by hand first (RenderingQuality.set_level), as an options menu would
#   --fps=N         target frame rate (default: the screen's)
#   --seconds=S     timed seconds per level (default 3)
# Prints the source and level before, each level's 95th percentile frame time, the pick, and the source after.
# Expected: a first run measures and picks; a later run does not measure again; after --hand it never measures.

var bench: QualityBenchmark

func _ready() -> void:
	var fps := 0.0
	var seconds := 3.0
	for a in OS.get_cmdline_user_args():
		if a == "--forget":
			RenderingQuality.forget_choice()
		elif a.begins_with("--hand="):
			RenderingQuality.set_level(int(a.substr(7)))
		elif a.begins_with("--fps="):
			fps = float(a.substr(6))
		elif a.begins_with("--seconds="):
			seconds = float(a.substr(10))

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.volumetric_fog_enabled = true
	env.volumetric_fog_density = 0.03
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(200, 200)
	ground.mesh = plane
	add_child(ground)
	for i in 24:
		var block := MeshInstance3D.new()
		block.mesh = BoxMesh.new()
		block.position = Vector3((i % 6) * 4 - 10, 0.5, -(i / 6) * 5 - 4)
		add_child(block)
		if i % 4 == 0:
			var l := OmniLight3D.new()
			l.position = block.position + Vector3(0, 2, 1)
			l.omni_range = 7
			l.shadow_enabled = true
			add_child(l)

	var cam := Camera3D.new()
	cam.name = "Camera"
	add_child(cam)
	var path := Path3D.new()
	path.name = "Fly"
	path.curve = Curve3D.new()
	path.curve.add_point(Vector3(0, 3, 6))
	path.curve.add_point(Vector3(-4, 2, -6))
	path.curve.add_point(Vector3(4, 2.5, -18))
	add_child(path)

	print("before: source %d level %d needs_auto_detect %s" % [RenderingQuality.get_level_source(), RenderingQuality.get_level(), RenderingQuality.needs_auto_detect()])
	bench = QualityBenchmark.new()
	bench.camera = NodePath("../Camera")
	bench.path = NodePath("../Fly")
	bench.seconds_per_level = seconds
	bench.warmup_seconds = 1.0
	bench.target_frame_rate = fps
	bench.level_measured.connect(func(level, ms, holds): print("level %d: %.2f ms (%s)" % [level, ms, "holds" if holds else "misses"]))
	bench.finished.connect(_on_finished)
	add_child(bench) # run_on_first_launch: starts by itself only when needs_auto_detect().
	await get_tree().create_timer(2.0).timeout
	if not bench.is_running():
		print("not measured")
		_report()

func _on_finished(level: int, results: Dictionary) -> void:
	print("picked %d from %s" % [level, results])
	var details := bench.get_details()
	for l in details:
		print("level %d parts: %s" % [l, details[l]])
	_report()

func _report() -> void:
	print("after: source %d level %d" % [RenderingQuality.get_level_source(), RenderingQuality.get_level()])
	print("EXIT")
	get_tree().quit()
