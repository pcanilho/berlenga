extends Node3D
# The weather sky held still (the weather stopped once its maps are baked): the same views from launch to launch, so two
# launches (BERLENGA_SKY_TABLE=0 and 1) can be compared (docs/ideas/mobile-sky-table.md). The project turns the sky's
# compute passes off, as a phone has none, so that the launch without the table draws as a phone would.
# --out=DIR where the stills go, --nosun leaves WeatherMap3D.sun_light empty, --alone draws the sky without a WeatherMap3D
var env := Environment.new()
var weather: Node
var out := "user://"
func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	for a in args:
		if a.begins_with("--out="):
			out = a.substr(6)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(out))
	var sun := DirectionalLight3D.new()
	add_child(sun)
	var cam := Camera3D.new()
	add_child(cam)
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	env.sky = Sky.new()
	env.sky.radiance_size = Sky.RADIANCE_SIZE_32
	var mat = ClassDB.instantiate("WeatherSkyMaterial")
	env.sky.sky_material = mat
	sun.rotation_degrees = Vector3(-25, 150, 0)
	if not args.has("--alone"):
		weather = ClassDB.instantiate("WeatherMap3D")
		weather.set("cloud_cover", 0.45)
		add_child(weather)
		if not args.has("--nosun"):
			weather.set("sun_light", weather.get_path_to(sun))
	var views := [["day", -25.0, Vector3(0, 14, -40)], ["into_sun", -12.0, Vector3(20, 12, 34)], ["low_sun", -4.0, Vector3(20, 8, 34)]]
	for v in views:
		sun.rotation_degrees.x = v[1]
		cam.look_at_from_position(Vector3(0, 3, 0), v[2])
		if weather:
			weather.process_mode = Node.PROCESS_MODE_INHERIT
			# The weather's own tables compile in the background, and a weather that stands still doesn't take them up.
			var from := Time.get_ticks_msec()
			while Time.get_ticks_msec() - from < 200000 and int(RenderingServer.get_rendering_not_ready_reasons()) != 0:
				await get_tree().process_frame
			for i in 6:
				await get_tree().physics_frame
			if weather.has_method("update_cloud_shadow"):
				weather.call("update_cloud_shadow")
			for i in 3:
				await get_tree().physics_frame
			weather.process_mode = Node.PROCESS_MODE_DISABLED
		var t := Time.get_ticks_msec()
		while Time.get_ticks_msec() - t < 200000 and (Time.get_ticks_msec() - t < 3000 or int(RenderingServer.get_rendering_not_ready_reasons()) != 0):
			await get_tree().process_frame
		print("RUN ", v[0])
		for i in 140:
			await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s/%s.png" % [out, v[0]])
		print("END ", v[0], " ", RenderingServer.call("get_perf_feature_counters").get("sky_table_texels", -1))
	get_tree().quit()
