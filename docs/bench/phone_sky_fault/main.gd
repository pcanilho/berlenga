extends "res://phone_scene.gd"
# The weather sky's clouds on a Galaxy S25 come out smooth, with small holes (issue 1203): the march never walks a cloud in its
# short steps, but in the first pixels of each group (29 Dec). A still and the GPU's time of the same view with that part of
# the shader written in other ways, then, with it right, of what makes the march cheaper. Half resolution, the phones' default.

const SETTLE := 70
const FRAMES := 50
# Name to [text of the sky's shader, what stands in its place] pairs. The same march each, but "flags": red where the refinement is
# on, green where the ray ends in short steps, blue where it is on and the ray does not.
const RAY := [
	["bool detail = fine || refine >= 1.0;", "bool detail = fine || ds_fine >= ds;"],
	["if (!fine && refine < 1.0 && !over) {", "if (!fine && ds_fine < ds && !over) {"],
]
const CONSTANT := [["float refine = AT_CUBEMAP_PASS ? cloud_radiance_refine : cloud_refine;", "const float refine = 0.33;"]]
const FLAGS := [["return vec4(float(dbg_iter - dbg_fine_empty - dbg_samp) / 1024.0, float(dbg_fine_empty) / 512.0, float(dbg_samp) / 8192.0, 0.0);",
		"return vec4(refine < 1.0 ? 0.5 : 0.05, fine ? 0.5 : 0.05, !fine && refine < 1.0 ? 0.5 : 0.05, 0.0);"]]
# Name to uniforms, each back at its default afterwards.
const SETTINGS := {
	"loop_off": {"cloud_clear_loop": false},
	"steps_48": {"cloud_steps": 48},
	"steps_32": {"cloud_steps": 32},
	"light_budget_8": {"cloud_light_budget": 8.0},
	"near_light_off": {"cloud_light_near": 0.0},
	"sky_probes_off": {"cloud_sky_occlusion_reach": 0.0},
	"cost_total": {"cloud_debug_cost": 1.0},
}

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
	add_child(weather)
	weather.set("sun_light", weather.get_path_to(sun))
	RenderingServer.set_frame_profiling_enabled(true)
	await get_tree().create_timer(15.0, true, false, true).timeout # The maps bake on worker threads.
	await _measure("base")
	var shader := _material.shader
	var code := shader.code
	var whole := _whole(code)
	shader.code = _changed(code, RAY)
	await _measure("fix_ray")
	shader.code = _changed(code, CONSTANT)
	await _measure("fix_constant")
	shader.code = whole
	await _measure("fix_whole")
	shader.code = _changed(whole, CONSTANT + RAY)
	await _measure("fixed")
	for key: String in SETTINGS:
		var before := {}
		for uniform: String in SETTINGS[key]:
			before[uniform] = _material.get_shader_parameter(uniform)
			_material.set_shader_parameter(uniform, SETTINGS[key][uniform])
		await _measure(key)
		for uniform: String in before:
			_material.set_shader_parameter(uniform, before[uniform])
	await _measure("fixed_again")
	# Every kind of cloud in the program, as before the hints.
	check(shader.code.contains(" HINT_SPECIALIZE_MOBILE ="), "all_kinds: the text is in the shader")
	shader.code = shader.code.replace(" HINT_SPECIALIZE_MOBILE =", " =")
	await _measure("all_kinds")
	shader.code = _changed(code, FLAGS)
	_material.set_shader_parameter("cloud_debug_cost", 2.0)
	await _measure("flags")
	finish()


func _changed(p_code: String, p_pairs: Array) -> String:
	for pair: Array in p_pairs:
		if p_code.contains("fine_n"): # _whole() has been there.
			pair = [_word(pair[0]), _word(pair[1])]
		check(p_code.contains(pair[0]), "the text is in the shader: " + pair[0])
		p_code = p_code.replace(pair[0], pair[1])
	return p_code


# The march's state "fine" as a whole number in place of a truth value.
func _whole(p_code: String) -> String:
	var from := p_code.find("	bool fine = false;")
	var to := p_code.find("	// Far clouds fade into the air.")
	check(from > 0 and to > from, "whole: the text is in the shader")
	return p_code.left(from) + _word(p_code.substr(from, to - from)) + p_code.substr(to)


func _word(p_text: String) -> String:
	p_text = p_text.replace("bool fine = false;", "int fine_n = 0;").replace("fine = true;", "fine_n = 1;").replace("fine = false;", "fine_n = 0;")
	var word := RegEx.create_from_string("\\bfine\\b")
	return word.sub(p_text, "(fine_n > 0)", true)


func _measure(p_key: String) -> void:
	var t := Time.get_ticks_msec()
	for i in 5:
		await RenderingServer.frame_post_draw
	while Time.get_ticks_msec() - t < 150000 and RenderingServer.get_rendering_not_ready_reasons() != 0:
		await RenderingServer.frame_post_draw
	var ready := Time.get_ticks_msec() - t
	for i in SETTLE:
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
