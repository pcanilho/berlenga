# Fallen blocks with the ground's own material on a valley floor: the light the ground reflects onto faces that see no
# sky (docs/ideas/terrain-material.md, "Light from the ground"), raster against path traced.
# xvfb-run -a godot --path docs/bench/ground_light --rendering-driver vulkan --resolution 640x360 --script blocks.gd -- --valley=1
#     --uplift=1.5 --sun=-120:260:-300 --out=/tmp/raster [--mode=pt --spp=8] [--snow=MM --exposure=0.4] [--occ=0] [--ssao=1] [--gi=sdfgi] [--frames=N] [--buffers=1]
# Ray-traced GI: rendering/raytraced_gi/enabled=true in project.godot, and --ready=1 --frames=80 (its shaders, then
# frames enough for its history). --bg=black leaves out the sky: the ground's bounced light alone.
extends SceneTree
func arg(n: String, d: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--%s=" % n):
			return a.get_slice("=", 1)
	return d
func _initialize() -> void:
	var raster := arg("mode", "raster") == "raster"
	var out := arg("out", "/tmp/gl/out")
	var world := Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := TerrainGenerator3D.new()
	for p in ["generate_on_ready", "glacial_enabled", "glacial_converged", "tile_erosion_enabled", "strata_enabled", "dunes_enabled"]:
		gen.set(p, false)
	for p in ["deposition", "moraine_age", "scree_age", "meander_age", "outwash_age"]:
		gen.set(p, 0.0)
	gen.size = Vector2(512, 512)
	gen.cell_size = 16.0
	gen.seed = 3
	gen.uplift = float(arg("uplift", "0.3"))
	world.add_child(gen)
	gen.generate()
	var env := Environment.new()
	var sky := Sky.new()
	var psm := ProceduralSkyMaterial.new()
	sky.sky_material = psm
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.pathtracing_sky_shader_enabled = true
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.tonemap_exposure = float(arg("exposure", "1"))
	env.pathtracing_enabled = not raster
	env.pathtracing_samples_per_pixel = int(arg("spp", "16"))
	env.pathtracing_max_bounces = 3
	if arg("gi", "") == "sdfgi":
		env.sdfgi_enabled = true
		env.sdfgi_use_occlusion = true
		env.sdfgi_min_cell_size = 0.2
	env.ssao_enabled = arg("ssao", "0") == "1"
	if arg("bg", "") == "black":
		env.sky = null
		env.background_mode = Environment.BG_COLOR
		env.background_color = Color.BLACK
		env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
		env.ambient_light_color = Color.BLACK
		env.ambient_light_energy = 0.0
	var we := WorldEnvironment.new()
	we.environment = env
	world.add_child(we)
	gen.sky_light_source = gen.get_path_to(we)
	var sun := DirectionalLight3D.new()
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 120.0
	world.add_child(sun)
	var land := Landscape3D.new()
	land.spacing = 1.0
	var tm := TerrainMaterial3D.new()
	tm.use_generator(gen)
	tm.sea_level = -1000.0
	tm.set("sky_occlusion", float(arg("occ", "1")))
	land.material = tm
	world.add_child(land)
	land.source = land.get_path_to(gen)
	land.rebuild()
	land.load_all_heights()
	var at := Vector3(float(arg("x", "0")), 0, float(arg("z", "0")))
	at.y = land.get_height(at)
	# --slope: the steepest ground within 150 m instead.
	if arg("slope", "0") == "1":
		var best := 0.0
		for z in range(-150, 151, 10):
			for x in range(-150, 151, 10):
				var q := Vector3(x, 0, z)
				var g := Vector2(land.get_height(q + Vector3(12, 0, 0)) - land.get_height(q - Vector3(12, 0, 0)), land.get_height(q + Vector3(0, 0, 12)) - land.get_height(q - Vector3(0, 0, 12))).length() / 24.0
				if g > best and g < 0.7:
					best = g
					at = Vector3(x, land.get_height(q), z)
		print("slope %.2f" % best)
	# --valley: the lowest ground within 200 m.
	if arg("valley", "0") == "1":
		var low := INF
		for z in range(-200, 201, 8):
			for x in range(-200, 201, 8):
				var h := land.get_height(Vector3(x, 0, z))
				if h < low:
					low = h
					at = Vector3(x, h, z)
		var hz := []
		for d in 8:
			var m := 0.0
			for r in range(8, 240, 8):
				var q := at + Vector3(cos(d * TAU / 8), 0, sin(d * TAU / 8)) * r
				m = maxf(m, rad_to_deg(atan((land.get_height(q) - at.y) / r)))
			hz.append(roundi(m))
		print("valley at %s, hills round it %s degrees" % [at, hz])
	seed(7)
	for i in 26:
		var m := MeshInstance3D.new()
		var b := BoxMesh.new()
		b.size = Vector3(randf_range(1.0, 2.8), randf_range(0.8, 2.0), randf_range(1.0, 2.6))
		m.mesh = b
		m.material_override = tm
		world.add_child(m)
		var p := at + Vector3(randf_range(-7, 7), 0, randf_range(-7, 4))
		p.y = land.get_height(p) + randf_range(0.2, 0.9)
		m.global_transform = Transform3D(Basis.from_euler(Vector3(randf_range(-0.7, 0.7), randf() * TAU, randf_range(-0.7, 0.7))), p)
	var cam := Camera3D.new()
	cam.fov = 60.0
	world.add_child(cam)
	var eye := at + Vector3(0, 0, 9.5)
	eye.y = land.get_height(eye) + 1.7
	cam.look_at_from_position(eye, at + Vector3(0, 0.4, 0))
	cam.make_current()
	land.camera = land.get_path_to(cam)
	var sf := arg("sun", "-300:300:-160").split(":")
	sun.look_at_from_position(at + Vector3(float(sf[0]), float(sf[1]), float(sf[2])), at)
	gen.sun_light = gen.get_path_to(sun)
	gen.sun_shadows = true
	if arg("snow", "0") != "0":
		var snow := SnowCover3D.new()
		snow.extent = 128.0
		snow.resolution = 256
		world.add_child(snow)
		snow.follow_target = snow.get_path_to(cam)
		snow.height_source = snow.get_path_to(land)
		await process_frame
		snow.add_snow(float(arg("snow", "0")), 100.0, false)
	var t0 := Time.get_ticks_usec()
	for i in 4000:
		tm.get_ground_albedo_at(Vector3((i % 63) * 8 - 250, 0, (i / 63) * 8 - 250))
	print("ground albedo: %.2f us a node (one thread, script call included), at the blocks %s" % [(Time.get_ticks_usec() - t0) / 4000.0, tm.get_ground_albedo_at(at)])
	var t := Time.get_ticks_msec()
	var n := 0
	while Time.get_ticks_msec() - t < 2000000:
		land.update_lods_from_camera()
		await RenderingServer.frame_post_draw
		# Traced light counts its frames from its shaders' first: those before it hold no history, or a stand-in's.
		n = n + 1 if not raster or arg("ready", "0") == "0" or RenderingServer.is_pathtracing_ready() else 0
		if n >= int(arg("frames", "14" if raster else "20")) and ((raster and arg("ready", "0") == "0") or RenderingServer.is_pathtracing_ready()):
			break
	for i in (2 if raster else 4):
		await RenderingServer.frame_post_draw
	get_root().get_texture().get_image().save_png(out + ".png")
	if arg("buffers", "0") == "1":
		env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
		for kv in [["alb", Viewport.DEBUG_DRAW_UNSHADED], ["nrm", Viewport.DEBUG_DRAW_NORMAL_BUFFER]]:
			get_root().debug_draw = kv[1]
			for i in 4:
				await RenderingServer.frame_post_draw
			get_root().get_texture().get_image().save_png("%s_%s.png" % [out, kv[0]])
		print("cam basis %s sun %s" % [cam.global_basis, sun.global_basis.z])
	print("saved %s after %d frames %.0f s, pt ready %s" % [out, n, (Time.get_ticks_msec() - t) / 1000.0, RenderingServer.is_pathtracing_ready()])
	quit()
