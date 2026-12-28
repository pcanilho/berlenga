extends "res://main.gd"
# Do small blown leaves, drawn wider and fewer (LeafFall3D.min_pixels), send as much light to the camera as at their size?
# 13,000 leaves 10 to 40 m away under the sun alone, standing still. Prints the sum of the picture's light, blue (which is
# nearly all shine) apart. Scale 0.5 without min_pixels is the control: it must read 1.00.
#
#   godot --path docs/bench/blown_leaves res://light.tscn --resolution 960x540 -- [--sun=DEGREES] [--seed=N] [--pt] [--tree=N] [--no-limiter]
#     --sun=0 is behind the camera, 90 to the side, 180 in front. Take the mean of 5 seeds: one is off by up to 5%, blue 10%. In front blue is off by up to 40%: 24 seeds.
#     --tree=N: the leaves of a TreeGenerator preset (0 oak, 3 Scots pine, 24 white pine), not bamboo's.
#     --no-limiter: without the roughness limiter, which dulls a leaf whose normal turns from pixel to pixel.


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	seed(1)
	var sun := DirectionalLight3D.new()
	sun.light_energy = 3.0
	for a in args:
		if a.begins_with("--seed="):
			seed(int(a.substr(7)))
		elif a.begins_with("--sun="):
			sun.rotation_degrees = Vector3(-50, float(a.substr(6)), 0)
	add_child(sun)
	if args.has("--no-limiter"):
		RenderingServer.screen_space_roughness_limiter_set_active(false, 0.25, 0.18)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.pathtracing_enabled = args.has("--pt")
	env.pathtracing_samples_per_pixel = 4
	env.pathtracing_max_bounces = 1
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	cam.position = Vector3(0, 1.7, 0)
	cam.rotation_degrees.x = 35.0
	cam.fov = 60.0
	add_child(cam)
	get_viewport().use_hdr_2d = true # The shine is brighter than white.
	fall.auto_crowns = false
	fall.max_leaves = 14000
	add_child(fall)
	_add_kinds()
	for i in 13000:
		var a := randf_range(-0.6, 0.6)
		var d := randf_range(10.0, 40.0)
		fall.drop_leaf(cam.position + Vector3(sin(a) * d, d * randf_range(0.2, 1.3), -cos(a) * d), randi() % 6)
	while RenderingServer.get_rendering_not_ready_reasons() != 0:
		await get_tree().process_frame
	for i in 60:
		await get_tree().process_frame
	Engine.time_scale = 1e-6 # The leaves stop.
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	var full := await _light(1.0, 0.0)
	for run: Array in [[0.5, 0.0], [0.5, 1.0], [1.0, 1.0]]:
		var light := await _light(run[0], run[1])
		print("LIGHT scale %.1f min_pixels %.1f: green %.3f blue %.3f of full size" % [run[0], run[1], light.y / full.y, light.z / full.z])
	get_tree().quit()


# The light of the whole picture, over nine shifts by thirds of a pixel.
func _light(p_scale: float, p_least: float) -> Vector3:
	get_viewport().scaling_3d_scale = p_scale
	fall.min_pixels = p_least
	var sum := Vector3()
	var pixel := deg_to_rad(60.0) / (get_viewport().get_texture().get_size().y * p_scale)
	for j in 9:
		cam.rotation = Vector3(deg_to_rad(35.0) + (j / 3 - 1) / 3.0 * pixel, (j % 3 - 1) / 3.0 * pixel, 0)
		for i in 3:
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGBF)
		var data := image.get_data().to_float32_array()
		for i in range(0, data.size(), 3):
			sum += Vector3(data[i], data[i + 1], data[i + 2])
	return sum
