extends Node3D
# rendering/pathtracing/haze_ray_by_share: the haze's light rays by chance have to keep the mean of the picture and may
# not add noise that shows. A slatted roof lets the sun into traced haze: shafts, deep shade, sunlit ground and open sky.
#
#   godot --path docs/bench/haze_ray --rendering-driver vulkan --fixed-fps 30 -- [options]
#   --share=on|off   the setting (on)
#   --clearance=on|off  rendering/pathtracing/sun_clearance_map (on); with --share=off the picture is the same to the bit
#   --sigma=S        the haze's extinction per metre (0.0003, some 13 km of visibility)
#   --frames=N       frames averaged (64) of --spp=N samples (4)
#   --out=FILE       the average and each value's variance between frames, raw 32 bit floats, RGB (haze_ray.bin)
# compare.py holds one against another: the means have to agree within their noise, and the noise should hardly grow.

var share := true
var clearance := true
var sigma := 0.0003
var frames := 64
var spp := 4
var out := "haze_ray.bin"


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		match kv[0]:
			"share": share = kv[1] != "off"
			"clearance": clearance = kv[1] != "off"
			"sigma": sigma = float(kv[1])
			"frames": frames = int(kv[1])
			"spp": spp = int(kv[1])
			"out": out = kv[1]
	ProjectSettings.set_setting("rendering/pathtracing/haze_ray_by_share", share)
	ProjectSettings.set_setting("rendering/pathtracing/sun_clearance_map", clearance)
	# What WeatherMap3D publishes: extinction, albedo, scale height, base; how far rays that reach the sky carry it.
	RenderingServer.global_shader_parameter_add("weather_haze_medium", RenderingServer.GLOBAL_VAR_TYPE_VEC4, Vector4(sigma, 0.9, 1200.0, 0.0))
	RenderingServer.global_shader_parameter_add("weather_haze_reach", RenderingServer.GLOBAL_VAR_TYPE_FLOAT, 1500.0)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.25, 0.35, 0.55)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.25, 0.35, 0.55)
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_max_bounces = 2
	env.pathtracing_denoiser = RenderingServer.PT_DENOISER_NONE
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-55, 150, 0) # against the view: the haze scatters forward
	sun.light_energy = 0.6
	sun.shadow_enabled = true
	add_child(sun)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 1.7, 14)
	camera.fov = 60
	add_child(camera)
	camera.look_at(Vector3(0, 2.2, 0))
	_box(Vector3(0, -0.5, -40), Vector3(200, 1, 200), Color(0.35, 0.32, 0.28))
	for i in 9:
		_box(Vector3(-6.0 + i * 1.1, 5, 0), Vector3(0.7, 0.2, 14), Color(0.3, 0.25, 0.2))
	_box(Vector3(-6.8, 2.5, 0), Vector3(0.3, 5, 14), Color(0.3, 0.25, 0.2))
	_box(Vector3(0, 2.5, -7), Vector3(14, 5, 0.3), Color(0.05, 0.05, 0.05))
	for i in 5:
		_box(Vector3(5.5, 1, 6 - i * 3), Vector3(0.6, 2, 0.6), Color(0.2, 0.5, 0.2))
	_run()


func _box(p_at: Vector3, p_size: Vector3, p_color: Color) -> void:
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	var mesh := BoxMesh.new()
	mesh.size = p_size
	mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = p_at
	add_child(instance)


func _run() -> void:
	get_viewport().use_hdr_2d = true # the picture in linear half floats
	for i in 12:
		await RenderingServer.frame_post_draw
	var sum := PackedFloat32Array()
	var squares := PackedFloat32Array()
	var size := Vector2i.ZERO
	for i in frames:
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		size = image.get_size()
		image.convert(Image.FORMAT_RGBF)
		var data := image.get_data().to_float32_array()
		if sum.is_empty():
			sum.resize(data.size())
			squares.resize(data.size())
		for k in data.size():
			sum[k] += data[k] / frames
			squares[k] += data[k] * data[k] / frames
	for k in sum.size():
		squares[k] = maxf(squares[k] - sum[k] * sum[k], 0.0)
	var file := FileAccess.open(out, FileAccess.WRITE)
	file.store_32(size.x)
	file.store_32(size.y)
	file.store_32(frames)
	file.store_buffer(sum.to_byte_array())
	file.store_buffer(squares.to_byte_array())
	var mean := 0.0
	for v in sum:
		mean += v / sum.size()
	print("HAZE_RAY share %s sigma %s, %d frames of %d samples: mean %.6f" % ["on" if share else "off", sigma, frames, spp, mean])
	get_tree().quit()
