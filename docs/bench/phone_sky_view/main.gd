extends "res://phone_scene.gd"
# The weather sky with clouds in view (docs/ideas/mobile-sky-table.md), at half and at full resolution in turn
# (rendering/environment/sky/reprojection_resolution): the frame's time and the GPU's of each, stills of both, and the
# clouds' share of the picture against the same view without them.

const SETTLE := 60
const FRAMES := 120
const RESOLUTION := "rendering/environment/sky/reprojection_resolution"

var _weather: Node


func _ready() -> void:
	if not stage("sky_view", 400.0):
		return
	get_viewport().scaling_3d_scale = 1.0
	sun.rotation_degrees = Vector3(-25, 150, 0)
	cam.look_at_from_position(Vector3(0, 3, 0), Vector3(0, 14, -40))
	var env: Environment = (get_children().filter(func(n: Node) -> bool: return n is WorldEnvironment)[0] as WorldEnvironment).environment
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.radiance_size = Sky.RADIANCE_SIZE_32
	env.sky.process_mode = Sky.PROCESS_MODE_INCREMENTAL
	env.sky.sky_material = ClassDB.instantiate("WeatherSkyMaterial")
	_weather = ClassDB.instantiate("WeatherMap3D")
	_weather.set("transition_time", 0.0) # The default takes ten minutes to bring clouds in.
	_weather.set("cloud_cover", 0.0)
	add_child(_weather)
	_weather.set("sun_light", _weather.get_path_to(sun))
	RenderingServer.set_frame_profiling_enabled(true)
	await _measure("clear")
	var clear := await shot("clear")
	_weather.set("cloud_cover", 0.45)
	await get_tree().create_timer(15.0, true, false, true).timeout # The maps bake on worker threads.
	for lap: Array in [["half", 1], ["full", 0], ["half_again", 1], ["full_again", 0]]:
		ProjectSettings.set_setting(RESOLUTION, lap[1])
		ProjectSettings.set_setting(RESOLUTION + ".mobile", lap[1])
		await _measure(lap[0])
		if not lap[0].ends_with("again"):
			var share := changed(await shot(lap[0]), clear)
			number(lap[0] + "_cloud_share", snappedf(share, 0.001))
			check(share > 0.1, "%s: clouds are in view (%.2f of the picture)" % [lap[0], share])
	# The sun jumps: the air has to follow within a few frames, without a rim of the old air round the clouds.
	sun.rotation_degrees.x = -8.0
	for i in 12:
		await RenderingServer.frame_post_draw
	await shot("sun_jumped")
	for i in 60:
		await RenderingServer.frame_post_draw
	await shot("sun_settled")
	finish()


func _measure(p_key: String) -> void:
	var t := Time.get_ticks_msec()
	while Time.get_ticks_msec() - t < 120000 and RenderingServer.get_rendering_not_ready_reasons() != 0:
		await RenderingServer.frame_post_draw
	for i in SETTLE:
		await RenderingServer.frame_post_draw
	var viewport := get_viewport().get_viewport_rid()
	var texels := 0
	var gpu := 0.0
	var parts := {}
	var rd := RenderingServer.get_rendering_device()
	var from := Time.get_ticks_usec()
	for i in FRAMES:
		await RenderingServer.frame_post_draw
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(viewport)
		texels = maxi(texels, RenderingServer.get_perf_feature_counters().get("sky_table_texels", 0))
		for k in rd.get_captured_timestamps_count() - 1:
			var part := rd.get_captured_timestamp_name(k)
			parts[part] = parts.get(part, 0.0) + (rd.get_captured_timestamp_gpu_time(k + 1) - rd.get_captured_timestamp_gpu_time(k)) / 1e6
	number(p_key + "_frame_ms", snappedf((Time.get_ticks_usec() - from) / 1000.0 / FRAMES, 0.01))
	number(p_key + "_gpu_ms", snappedf(gpu / FRAMES, 0.01))
	number(p_key + "_table_texels", texels)
	var names := parts.keys()
	names.sort_custom(func(a: String, b: String) -> bool: return parts[a] > parts[b])
	for part: String in names.slice(0, 8):
		print("SKY_VIEW %s: %s %.2f ms" % [p_key, part, parts[part] / FRAMES])
	print("SKY_VIEW %s: frame %.2f ms, GPU %.2f ms, table texels %d" % [p_key, report[p_key + "_frame_ms"], report[p_key + "_gpu_ms"], texels])
