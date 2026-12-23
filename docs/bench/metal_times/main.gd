extends Node3D
# GPU render times on a real device: they must be above 0 and grow with the pixels drawn. OUT=<folder> for the stills.
func _ready() -> void:
	var out := OS.get_environment("OUT")
	var tag := OS.get_environment("TAG")
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.3, 0.4, 0.5)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.5, 0.5)
	env.glow_enabled = true
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var ground := MeshInstance3D.new()
	ground.mesh = PlaneMesh.new()
	ground.mesh.size = Vector2(30, 30)
	add_child(ground)
	for i in 40:
		var m := MeshInstance3D.new()
		m.mesh = SphereMesh.new() if i % 2 else BoxMesh.new()
		m.position = Vector3(i % 8 - 3.5, 0.5, i / 8 * 1.5 - 4.0)
		m.scale = Vector3.ONE * 0.8
		add_child(m)
	for i in 6:
		var l := OmniLight3D.new()
		l.position = Vector3(i - 2.5, 1.5, 0)
		l.light_color = Color.from_hsv(i / 6.0, 0.7, 1.0)
		l.omni_range = 4.0
		add_child(l)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 5, 8), Vector3.ZERO)
	var vp := get_viewport()
	var rid := vp.get_viewport_rid()
	print("DEVICE %s | %s | %s" % [RenderingServer.get_video_adapter_name(), RenderingServer.get_current_rendering_driver_name(), RenderingServer.get_current_rendering_method()])
	RenderingServer.viewport_set_measure_render_time(rid, true)
	var mean := {}
	for scale: float in [0.25, 0.5, 1.0, 2.0, 0.25]:
		vp.scaling_3d_scale = scale
		for i in 40:
			await RenderingServer.frame_post_draw
		var gpu: Array[float] = []
		var wall := Time.get_ticks_usec()
		for i in 60:
			await RenderingServer.frame_post_draw
			gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(rid))
		wall = Time.get_ticks_usec() - wall
		gpu.sort()
		mean[scale] = gpu[30]
		print("TIMES %s scale %.2f: gpu median %.3f ms, least %.3f, most %.3f; whole frame %.3f ms" % [tag, scale, gpu[30], gpu[0], gpu[59], wall / 60000.0])
	# Off and on again: no stale time in the first readings.
	RenderingServer.viewport_set_measure_render_time(rid, false)
	for i in 30:
		await RenderingServer.frame_post_draw
	RenderingServer.viewport_set_measure_render_time(rid, true)
	var first := ""
	for i in 8:
		await RenderingServer.frame_post_draw
		first += " %.3f" % RenderingServer.viewport_get_measured_render_time_gpu(rid)
	print("TIMES %s switched back on:%s" % [tag, first])
	vp.scaling_3d_scale = 1.0
	await RenderingServer.frame_post_draw
	await RenderingServer.frame_post_draw
	if out != "":
		vp.get_texture().get_image().save_png(out.path_join(tag + ".png"))
	print("TIMES %s %s" % [tag, "PASS" if mean[0.25] > 0.0 and mean[2.0] > mean[0.25] else "FAIL"])
	get_tree().quit()
