# The sea's settled shader is the same on every run (physics/physx_3d/water/settled_uniforms): the same scene, a boat's wake
# and a lamp in it, run at three frame rates, asks for the same shader sources each time. A list of shaders recorded on one
# machine can only then hold the ones that a phone asks for.
# godot --path docs/bench/water_surface --script settled_same_test.gd [-- --dump=DIR]
extends SceneTree

const LAST := "const bool raster_reflections" # only the last settled shader has it, 3 s after the first is drawn
const PATIENCE := 150.0 # s, for its compile
const AFTER := 4.0 # s, for one too many

var fails := 0
var ready_right := true


func _initialize() -> void:
	ProjectSettings.set_setting("physics/physx_3d/water/settled_uniforms", true)
	var dump := ""
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--dump="):
			dump = arg.trim_prefix("--dump=")
	var runs: Array[PackedStringArray] = []
	for delay: int in [0, 45, 110]: # ms added to every frame
		runs.push_back(await _run(delay))
		if not dump.is_empty():
			for i in runs[-1].size():
				FileAccess.open(dump.path_join("sea_%d_%d.txt" % [delay, i]), FileAccess.WRITE).store_string(runs[-1][i])
	_check("the shader settles (%d sources)" % runs[0].size(), not runs[0].is_empty() and runs[0][-1].contains(LAST))
	for i in range(1, runs.size()):
		var others := _lines_apart(runs[0][-1], runs[i][-1])
		_check("run %d ends with the first run's shader (%s)" % [i + 1, "same" if others.is_empty() else ", ".join(others)], others.is_empty())
		_check("run %d asks for no other shader on its way" % (i + 1), runs[i] == runs[0])
	for measured: String in ["float crest_sigma", "vec3 raster_sky_irradiance", "float foam_crest_threshold", "float surface_top"]:
		_check("%s stays a uniform" % measured, runs[0][-1].contains("uniform " + measured))
	_check("the wake in the scene stays a uniform", runs[0][-1].contains("uniform vec4 wake_rect_0"))
	_check("wakes the scene doesn't have are ruled out", runs[0][-1].contains("const vec4 wake_rect_1"))
	_check("is_shader_ready() turns true with the last shader, not before", ready_right)
	print("SETTLED_SAME_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(fails)


# The settled sources drawn, in order.
func _run(delay: int) -> PackedStringArray:
	var scene := Node3D.new()
	root.add_child(scene)
	var camera := Camera3D.new()
	scene.add_child(camera)
	camera.look_at_from_position(Vector3(0, 6, 12), Vector3.ZERO)
	var world := WorldEnvironment.new()
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_SKY
	world.environment.sky = Sky.new()
	world.environment.sky.sky_material = ProceduralSkyMaterial.new()
	scene.add_child(world)
	scene.add_child(DirectionalLight3D.new())
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(3, 2, 0)
	scene.add_child(lamp)
	var water := PhysXWaterSurface3D.new()
	scene.add_child(water)
	var boat := Node3D.new()
	scene.add_child(boat)
	var wake := PhysXWaterWake3D.new()
	wake.hull_length = 4.0
	wake.hull_beam = 1.5
	boat.add_child(wake)
	wake.water_surface_path = wake.get_path_to(water)
	var sources: PackedStringArray = []
	var from := Time.get_ticks_msec()
	var until := from + int(PATIENCE * 1000.0)
	while Time.get_ticks_msec() < until:
		if delay > 0:
			OS.delay_msec(delay)
		await process_frame
		var t := (Time.get_ticks_msec() - from) / 1000.0
		boat.position.x = clampf((t - 2.0) * 1.5, 0.0, 6.0) # sets off once the first shader is there
		var code := (water.water_material as ShaderMaterial).shader.code
		if water.is_shader_ready() != code.contains(LAST):
			ready_right = false
		if code.contains("const float foam_crisp") and (sources.is_empty() or sources[-1] != code):
			sources.push_back(code)
			if code.contains(LAST):
				until = Time.get_ticks_msec() + int(AFTER * 1000.0)
	scene.queue_free()
	await process_frame
	await process_frame
	return sources


func _lines_apart(a: String, b: String) -> PackedStringArray:
	var had := a.split("\n")
	var apart: PackedStringArray = []
	for line in b.split("\n"):
		if (line.begins_with("const ") or line.begins_with("uniform ")) and not had.has(line):
			apart.push_back(line.left(90))
	return apart


func _check(what: String, ok: bool) -> void:
	print("%s: %s" % [what, "ok" if ok else "FAIL"])
	fails += int(not ok)
