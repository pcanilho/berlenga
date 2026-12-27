extends "res://phone_scene.gd"
# phone_sky_steps with the clouds in the sky's one general shader, as before BERLENGA_SKY_LAYER_VARIANTS. Run it last: it ends the
# app on a phone that loses its device.
# Why a phone loses its graphics device in the weather sky: a pass that lasts too long, or a real fault. The sky is drawn
# in a small viewport of its own, from a few hundred pixels up to a whole screen, one line in the log before and after each
# size: "SKY_STEP". Lost at a size whose neighbours below took seconds: the time. Lost while they took milliseconds: a fault.
# The cheap questions first, since the first loss ends the run:
#   the shader as it is, with one copy of the clouds' density (cloud_merged_march), without clouds, with a WeatherMap3D.

const SIZES := [Vector2i(64, 64), Vector2i(128, 128), Vector2i(256, 256), Vector2i(512, 512), Vector2i(1024, 1024), Vector2i(1080, 2340)]

var _view: SubViewport
var _sky: Sky
var _env: Environment


func _ready() -> void:
	OS.set_environment("BERLENGA_SKY_LAYER_VARIANTS", "0") # read when the first sky shader compiles
	if not stage("sky_old"):
		return
	_view = SubViewport.new()
	_view.own_world_3d = true
	_view.size = SIZES[0]
	_view.render_target_update_mode = SubViewport.UPDATE_DISABLED
	add_child(_view)
	RenderingServer.viewport_set_measure_render_time(_view.get_viewport_rid(), true)
	var eye := Camera3D.new()
	_view.add_child(eye)
	eye.look_at_from_position(Vector3(0, 3, 20), Vector3(0, 14, -40))
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-45, 150, 0)
	_view.add_child(light)
	_env = Environment.new()
	_env.background_mode = Environment.BG_SKY
	_env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR # nothing asks for the radiance map until the last steps
	_env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	eye.environment = _env

	for variant in ["as it is", "one density", "no clouds", "weather map"]:
		_new_sky(variant)
		for i in 3:
			await _step(variant, SIZES[i])
	for variant in ["no clouds", "one density", "as it is"]:
		_new_sky(variant)
		for i in SIZES.size():
			await _step(variant + ", large", SIZES[i])
	# The radiance map, drawn whole in one frame as a new sky's is.
	_env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	for radiance in [Sky.RADIANCE_SIZE_32, Sky.RADIANCE_SIZE_64, Sky.RADIANCE_SIZE_128, Sky.RADIANCE_SIZE_256]:
		_new_sky("as it is", radiance)
		await _step("radiance %d" % (32 << radiance), SIZES[0])
	check(true, "every size drawn")
	finish()


func _new_sky(p_variant: String, p_radiance := Sky.RADIANCE_SIZE_32) -> void:
	for n in _view.get_children():
		if n.is_class("WeatherMap3D"):
			n.free()
	var m: Material = ClassDB.instantiate("WeatherSkyMaterial")
	if p_variant == "one density":
		m.set("cloud_merged_march", true)
	elif p_variant == "no clouds":
		m.set("shader_parameter/cloud_cover", 0.0)
	_sky = Sky.new()
	_sky.radiance_size = p_radiance
	_sky.process_mode = Sky.PROCESS_MODE_INCREMENTAL
	_sky.sky_material = m
	_env.sky = _sky
	if p_variant == "weather map":
		var weather: Node = ClassDB.instantiate("WeatherMap3D")
		weather.set("cloud_cover", 0.35)
		_view.add_child(weather)


# Sixteen frames of one size: the longest and the mean time on the graphics card.
func _step(p_name: String, p_size: Vector2i) -> void:
	var key := "%s %dx%d" % [p_name, p_size.x, p_size.y]
	print("SKY_STEP %s: begins" % key)
	_view.size = p_size
	var began := Time.get_ticks_msec()
	_view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	await RenderingServer.frame_post_draw
	var first := Time.get_ticks_msec() - began
	var most := 0.0
	var sum := 0.0
	for i in 16:
		await RenderingServer.frame_post_draw
		var ms := RenderingServer.viewport_get_measured_render_time_gpu(_view.get_viewport_rid())
		most = maxf(most, ms)
		sum += ms
	_view.render_target_update_mode = SubViewport.UPDATE_DISABLED
	print("SKY_STEP %s: drawn, first frame %d ms, GPU longest %.2f ms, mean %.2f ms" % [key, first, most, sum / 16.0])
	number(key.replace(" ", "_"), snappedf(most, 0.01))
	await get_tree().process_frame
