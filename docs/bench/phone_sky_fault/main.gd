extends "res://phone_scene.gd"
# The weather sky's clouds on a Galaxy S25 come out smooth, with small holes (issue 1203): the erosion of their edges is
# missing. A still and the GPU's time of the same view with one part of the shader changed at a time, then with cheaper
# settings. Half resolution, the phones' default.

const SETTLE := 70
const FRAMES := 50
const DETAIL := "bool detail = fine || refine >= 1.0;"
const LAST := "	if (cloud_debug_cost > 0.5 && !AT_HALF_RES_PASS && !AT_QUARTER_RES_PASS && !AT_CUBEMAP_PASS) {"
# Name to [text of the sky's shader, what stands in its place].
const CODE := {
	"detail_always": [DETAIL, "bool detail = true;"],
	"detail_by_step": [DETAIL, "bool detail = st < ds * 0.999 || refine >= 1.0;"],
	"detail_first_level": ["textureLod(cloud_detail, qd, max(log2(p_step / (texel * 0.125)), 0.0))", "textureLod(cloud_detail, qd, 0.0)"],
	"texture": [LAST, "	if (!AT_HALF_RES_PASS && !AT_QUARTER_RES_PASS && !AT_CUBEMAP_PASS) {\n		COLOR = textureLod(cloud_detail, vec3(SCREEN_UV * 2.0, 0.3), floor(SCREEN_UV.x * 4.0)).rgb;\n	}\n" + LAST],
}
# Name to uniforms, each back at its default afterwards.
const SETTINGS := {
	"steps_32": {"cloud_steps": 32},
	"near_light_off": {"cloud_light_near": 0.0},
	"sky_probes_off": {"cloud_sky_occlusion_reach": 0.0},
	"light_budget_8": {"cloud_light_budget": 8.0},
	"sample_budget_32": {"cloud_sample_budget": 32.0},
	"refine_half": {"cloud_refine": 0.5},
	"cost_total": {"cloud_debug_cost": 1.0},
	"cost_kinds": {"cloud_debug_cost": 2.0},
}
const FAIR := [
	["k < 2; k++", "k < 0; k++"],
	["uniform int cloud_storm_count = 0;", "const int cloud_storm_count = 0;"],
	["uniform float cloud_mid_cover = 0.0;", "const float cloud_mid_cover = 0.0;"],
	["uniform float cloud_high_cover = 0.0;", "const float cloud_high_cover = 0.0;"],
	["vec4 con = march_contrails(cam, rd, sun_dir, sun_high, ambient_top, p_pixel, d_con);", "vec4 con = vec4(0.0, 0.0, 0.0, 1.0);\n	d_con = 0.0;"],
	["uniform int town_count = 0;", "const int town_count = 0;"],
	["uniform int cloud_light_count = 0;", "const int cloud_light_count = 0;"],
]

var _material: ShaderMaterial


func _ready() -> void:
	if not stage("sky_fault", 400.0):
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
	for key: String in SETTINGS:
		var before := {}
		for uniform: String in SETTINGS[key]:
			before[uniform] = _material.get_shader_parameter(uniform)
			_material.set_shader_parameter(uniform, SETTINGS[key][uniform])
		await _measure(key)
		for uniform: String in before:
			_material.set_shader_parameter(uniform, before[uniform])
	await _measure("base_again")
	var shader := _material.shader
	var code := shader.code
	# The fair sky's cumulus alone: no waves, storms, sheets, contrails, towns or lamps in the program.
	var small := code
	for pair: Array in FAIR:
		check(small.contains(pair[0]), "fair_sky: the text is in the shader")
		small = small.replace(pair[0], pair[1])
	shader.code = small
	await _measure("fair_sky")
	for key: String in CODE:
		check(code.contains(CODE[key][0]), "%s: the text is in the shader" % key)
		shader.code = code.replace(CODE[key][0], CODE[key][1])
		await _measure(key)
	shader.code = code
	_material.set("cloud_merged_march", false)
	await _measure("two_loops")
	finish()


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
