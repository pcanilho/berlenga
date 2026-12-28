extends "res://phone_scene.gd"
# What the clouds cost a phone's processor: WeatherMap3D bakes the ground's cloud shadow, the sky's shadow and the light grid
# on worker threads, once per cloud_shadow_interval. Counts the rounds and the workers' time over real seconds, at the
# default interval and at 4 s. cores = the workers' time over the clock's: 0.1 is a tenth of one core, all the time.

const SETTLE := 15.0
const SECONDS := 40.0

var _weather: Node


func _ready() -> void:
	if not stage("clouds", 400.0):
		return
	sun.rotation_degrees = Vector3(-45, 150, 0)
	cam.look_at_from_position(Vector3(0, 3, 20), Vector3(0, 14, -40))
	var env: Environment = (get_children().filter(func(n: Node) -> bool: return n is WorldEnvironment)[0] as WorldEnvironment).environment
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	# One thing more at a time: the log then says with which a driver gives up.
	await _step("plain sky")
	env.sky.process_mode = Sky.PROCESS_MODE_INCREMENTAL
	env.sky.sky_material = ClassDB.instantiate("WeatherSkyMaterial")
	await _step("weather sky, reflections one level a frame")
	_weather = ClassDB.instantiate("WeatherMap3D")
	_weather.set("transition_time", 0.0) # The default takes ten minutes to bring clouds in.
	_weather.set("cloud_cover", 0.0)
	add_child(_weather)
	await _step("weather map without clouds")
	_weather.set("cloud_cover", 0.35)
	await _step("clouds")
	_weather.set("sun_light", _weather.get_path_to(sun))
	await _step("cloud shadows of the sun")
	env.sky.process_mode = Sky.PROCESS_MODE_REALTIME
	await _step("reflections whole every frame")
	number("cores_of_this_phone", OS.get_processor_count())
	await _measure("default", _weather.get("cloud_shadow_interval"))
	var image := await shot("sky")
	check(changed(image, _flat(image)) > 0.2, "the sky shows clouds")
	await _measure("every_4s", 4.0)
	finish()


func _step(p_name: String) -> void:
	print("CLOUD_STEP %s: begins" % p_name)
	for i in 3: # The first of them compiles, for up to a minute on a phone.
		await RenderingServer.frame_post_draw
	print("CLOUD_STEP %s: three frames drawn" % p_name)
	await get_tree().create_timer(4.0, true, false, true).timeout
	print("CLOUD_STEP %s: held for 4 s, GPU %.2f ms" % [p_name, RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())])


func _measure(p_key: String, p_interval: float) -> void:
	_weather.set("cloud_shadow_interval", p_interval)
	await get_tree().create_timer(SETTLE, true, false, true).timeout
	var before := RenderingServer.get_perf_feature_counters()
	var from := Time.get_ticks_usec()
	var frames := Engine.get_frames_drawn()
	await get_tree().create_timer(SECONDS, true, false, true).timeout
	var after := RenderingServer.get_perf_feature_counters()
	var seconds := (Time.get_ticks_usec() - from) / 1e6
	var rounds: int = after.cloud_bakes - before.cloud_bakes
	var drawn: int = after.cloud_bakes_drawn - before.cloud_bakes_drawn
	var us: int = after.cloud_bake_us - before.cloud_bake_us
	number(p_key + "_interval_s", p_interval)
	number(p_key + "_fps", snappedf((Engine.get_frames_drawn() - frames) / seconds, 0.1))
	number(p_key + "_rounds_a_second", snappedf(rounds / seconds, 0.01))
	number(p_key + "_rounds_drawn_once", drawn)
	number(p_key + "_rounds", rounds)
	number(p_key + "_ms_a_round", snappedf(us / 1000.0 / maxi(rounds, 1), 0.1))
	number(p_key + "_cores", snappedf(us / 1e6 / seconds, 0.001))
	number(p_key + "_gpu_ms", snappedf(RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()), 0.01))
	check(rounds > 0, "%s: the clouds are baked (%d rounds)" % [p_key, rounds])
	check(drawn > 0, "%s: rounds draw each cloud once (%d of %d)" % [p_key, drawn, rounds])


func _flat(p_like: Image) -> Image:
	var image := Image.create(p_like.get_width(), p_like.get_height(), false, p_like.get_format())
	image.fill(p_like.get_pixel(p_like.get_width() / 2, 2))
	return image
