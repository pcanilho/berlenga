extends "res://phone_scene.gd"
# The weather sky's clouds on a Galaxy S25 (issue 1203): some versions of the sky's program draw only the first pixels of each group
# right, others all (30 Dec). A still and the GPU's time of one sky with several versions, and with --pipeline-stats what the
# driver says it built for each. Half resolution, the phones' default.

const SETTLE := 50
const FRAMES := 30
# Pairs of the shader's text and what stands in its place.
const CONSTANT := [["float refine = AT_CUBEMAP_PASS ? cloud_radiance_refine : cloud_refine;", "const float refine = 0.33;"]]

# Leaner versions of the clouds' loop that draw the same picture.
const LEAN := preload("res://lean_pairs.gd")

var _material: ShaderMaterial


func _ready() -> void:
	if not stage("sky_fault", 1500.0):
		return
	get_viewport().scaling_3d_scale = 1.0
	sun.rotation_degrees = Vector3(-25, 150, 0)
	cam.look_at_from_position(Vector3(0, 3, 0), Vector3(0, 14, -40))
	var env: Environment = (get_children().filter(func(n: Node) -> bool: return n is WorldEnvironment)[0] as WorldEnvironment).environment
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.radiance_size = Sky.RADIANCE_SIZE_32
	env.sky.process_mode = Sky.PROCESS_MODE_INCREMENTAL
	_material = ClassDB.instantiate("WeatherSkyMaterial")
	env.sky.sky_material = _material
	var weather: Node = ClassDB.instantiate("WeatherMap3D")
	weather.set("transition_time", 0.0) # The default takes ten minutes to bring clouds in.
	weather.set("cloud_cover", 0.45)
	Engine.time_scale = 0.0 # Every still shows the same sky.
	add_child(weather)
	weather.set("sun_light", weather.get_path_to(sun))
	RenderingServer.set_frame_profiling_enabled(true)
	await get_tree().create_timer(15.0, true, false, true).timeout # The maps bake on worker threads.
	print("SKY_PROGRAM base")
	var budget: Variant = _material.get_shader_parameter("cloud_light_budget")
	await _measure("base")
	var shader := _material.shader
	var code := shader.code
	# Each is a program of its own. Right or wrong shows in its still, what the driver built in the PIPELINE_STATS lines before it.
	# The versions that were wrong on 30 Dec first as they are, then with the leaner loop, which holds a sixth less at its
	# fullest point, and with nothing left without a first value. Those pictures should be right.
	var all := code.replace(" HINT_SPECIALIZE_MOBILE =", " =")
	var town := code.replace(" town_count HINT_SPECIALIZE_MOBILE", " town_count")
	check(town != code, "the hint is in the shader: town_count")
	for pairs: String in LEAN.PAIRS:
		await _program(shader, "base_" + pairs, _changed(code, LEAN.PAIRS[pairs]))
	for wrong: Array in [["constant", _changed(code, CONSTANT)], ["all", all], ["town", town]]:
		await _program(shader, wrong[0], wrong[1])
		for pairs: String in LEAN.PAIRS:
			await _program(shader, wrong[0] + "_" + pairs, _changed(wrong[1], LEAN.PAIRS[pairs]))
	await _program(shader, "base_again", code)
	_material.set_shader_parameter("cloud_light_budget", 8.0)
	await _program(shader, "budget_8", code)
	await _program(shader, "budget_8_lean", _changed(code, LEAN.PAIRS["lean"]))
	_material.set_shader_parameter("cloud_light_budget", budget)
	finish()


func _program(p_shader: Shader, p_key: String, p_code: String, p_no_opt := false) -> void:
	var only := OS.get_environment("SKY_ONLY") # Names, comma between: a desktop check of a few.
	if only != "" and not only.split(",").has(p_key):
		return
	OS.set_environment("BERLENGA_LAB_NO_OPT", "1" if p_no_opt else "0")
	print("SKY_PROGRAM ", p_key)
	p_shader.code = p_code + "\n// %s\n" % p_key
	await _measure(p_key)


func _changed(p_code: String, p_pairs: Array) -> String:
	for pair: Array in p_pairs:
		check(p_code.count(pair[0]) == 1, "the text is once in the shader: " + pair[0].left(120))
		p_code = p_code.replace(pair[0], pair[1])
	return p_code


func _measure(p_key: String) -> void:
	var t := Time.get_ticks_msec()
	for i in 5:
		await RenderingServer.frame_post_draw
	while Time.get_ticks_msec() - t < 150000 and RenderingServer.get_rendering_not_ready_reasons() != 0:
		await RenderingServer.frame_post_draw
	var ready := Time.get_ticks_msec() - t
	for i in SETTLE:
		await RenderingServer.frame_post_draw
	while Engine.get_frames_drawn() % 256 != 0: # The same jitter in every still.
		await RenderingServer.frame_post_draw
	var viewport := get_viewport().get_viewport_rid()
	var gpu := 0.0
	var march := 0.0
	var rd := RenderingServer.get_rendering_device()
	for i in FRAMES:
		await RenderingServer.frame_post_draw
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(viewport)
		for k in rd.get_captured_timestamps_count() - 1:
			if rd.get_captured_timestamp_name(k).contains("Sky Half Res ("):
				march += (rd.get_captured_timestamp_gpu_time(k + 1) - rd.get_captured_timestamp_gpu_time(k)) / 1e6
	number(p_key + "_gpu_ms", snappedf(gpu / FRAMES, 0.01))
	number(p_key + "_march_ms", snappedf(march / FRAMES, 0.01))
	print("SKY_FAULT %s: GPU %.2f ms, clouds' march %.2f ms, ready after %d ms" % [p_key, gpu / FRAMES, march / FRAMES, ready])
	await shot(p_key)
