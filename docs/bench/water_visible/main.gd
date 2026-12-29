extends Node3D
# The water's caustics map is drawn only in a view that sees water it lights (RendererRD::VisibleDraws). A pool behind a
# wall: the camera looks at the wall, then jumps past it, and the still is that first frame with the pool in it.
#
#   godot --path docs/bench/water_visible --fixed-fps 30 -- [options]
#     --always     ask for the map (get_caustics_texture()), which draws it every step: the same still, bit for bit
#     --off        no caustics: the still must differ, or the test shows nothing
#     --msaa       4x MSAA
#     --pt[=N]     path traced with N transparency layers (0: the transparent pass runs after the trace)
#     --pt-late    with --pt: raster behind the wall, so the water rests, and the trace starts with the jump past it
#     --under      the camera goes under the water, with the caustics' shafts on (underwater_caustic_shafts)
#     --scale=S    3D resolution scale (1)
#     --hidden=N   frames behind the wall (20)
#     --shown=N    frames past it before the still (1)
#     --out=FILE   still (water_visible.png); FILE.hidden.png is the last frame behind the wall
#     --wade       only checks that the underwater passes are drawn with the eyes at the water and not over it
#                    (=over: only over it, to count its pixels with BERLENGA_PEEL_SHADE_TWICE=0 on a software driver)
#     --beyond     only checks that a first dive 40 m past the simulated square of an open water gets the underwater
#                  passes (WATER_BEYOND_RESULT)
#     --deep       as --under, 25 m down in 40 m of water, below the caustics' reach: with --shown=5 the light on the floor
#                  has to keep moving
#     --awake      physics/physx_3d/water/rest_when_unseen off: the water steps every frame. Give both runs --hidden=120
#                  (or 121 .. 127, the frames since the last full step), so the other one rests behind the wall
#     --cascades=N wave cascades (1); --storm: 15 m/s of wind over 30 km, with whitecaps
#     --no-foam    no whitecaps or shore foam: the one part that is up to seven frames old in the first frame back, so
#                  without it that frame is the same bit for bit
#     --float      a buoyant box in the pool while the camera is behind the wall: prints its height every tenth frame,
#                  and what keeps the water awake
# With RD_PIPELINE_STATS=1 "Water caustics" must count no vertices behind the wall.

var args := {}


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	_run.call_deferred()


func _box(size: Vector3, at: Vector3, checker: bool) -> void:
	var m := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = size
	m.mesh = b
	m.position = at
	var mat := StandardMaterial3D.new()
	if checker:
		var img := Image.create(64, 64, false, Image.FORMAT_RGB8)
		for y in 64:
			for x in 64:
				img.set_pixel(x, y, Color(0.75, 0.7, 0.6) if (x / 8 + y / 8) % 2 == 0 else Color(0.6, 0.55, 0.48))
		mat.albedo_texture = ImageTexture.create_from_image(img)
		mat.uv1_triplanar = true
		mat.uv1_scale = Vector3(0.25, 0.25, 0.25)
	else:
		mat.albedo_color = Color(0.5, 0.5, 0.5)
	m.material_override = mat
	add_child(m)


func _floating_box(water: Node3D) -> Node3D:
	var body := RigidBody3D.new()
	body.position = Vector3(0, 0.3, 0)
	var shape := CollisionShape3D.new()
	shape.shape = BoxShape3D.new()
	body.add_child(shape)
	var floats := PhysXBuoyancy3D.new()
	floats.volume_mode = 1 # Shapes
	floats.mass_from_densities = true
	floats.default_density = 500.0
	body.add_child(floats)
	add_child(body)
	floats.water_surface_path = floats.get_path_to(water)
	return body


func _shoot(path: String) -> void:
	await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("[water_visible] saved ", path)


# A first dive 40 m past the simulated square of an open water: the underwater passes must come there too.
func _dive_beyond(p_water: PhysXWaterSurface3D, p_cam: Camera3D) -> void:
	p_cam.position = Vector3(48, -1.2, 0)
	var shown := false
	for i in 600:
		await get_tree().process_frame
		for c in p_water.get_children(true):
			var m := c as MeshInstance3D
			var over := m.material_override as ShaderMaterial if m != null and m.is_visible_in_tree() else null
			shown = shown or (over != null and over.get_shader_parameter("underwater_active") == true)
		if shown and i > 10:
			break
	print("WATER_BEYOND_RESULT ", "PASS" if shown else "FAIL: no underwater pass is drawn")
	get_tree().quit(0 if shown else 1)


# The eyes at several heights over the water, then half and all the way under: whether the underwater passes are drawn.
func _wade(water: PhysXWaterSurface3D, cam: Camera3D) -> void:
	var eyes := [1.7, 1.2] if args["wade"] == "over" else [1.7, 1.2, 0.25, 0.0, -0.3, -1.2]
	cam.look_at_from_position(Vector3(0, eyes[-1], 6), Vector3(0, eyes[-1] - 0.6, 0))
	for i in 30:
		await get_tree().process_frame
	while RenderingServer.get_rendering_not_ready_reasons() != 0:
		await get_tree().process_frame
	var ok := true
	for eye: float in eyes:
		cam.look_at_from_position(Vector3(0, eye, 6), Vector3(0, eye - 0.6, 0))
		for i in 12:
			await get_tree().process_frame
		var fog := false
		for c in water.get_children(true):
			var m := (c as MeshInstance3D).material_override as ShaderMaterial if c is MeshInstance3D else null
			fog = fog or (m != null and m.shader != null and m.shader.code.contains("#define UNDERWATER_FOG") and (c as MeshInstance3D).visible)
		var good := fog == (eye < 0.5)
		ok = ok and good
		print("WATER_WADE eye=%.2f water=%.3f underwater_passes=%s%s" % [eye, water.sample_height(cam.position), fog, "" if good else " WRONG"])
		await _shoot("%s.eye%.2f.png" % [args.get("out", "water_wade.png"), eye])
	print("WATER_WADE_RESULT ", "PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


func _run() -> void:
	if args.has("msaa"):
		get_viewport().msaa_3d = Viewport.MSAA_4X
	get_viewport().scaling_3d_scale = float(args.get("scale", "1"))
	ProjectSettings.set_setting("physics/physx_3d/water/rest_when_unseen", not args.has("awake"))
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-60, 30, 0)
	add_child(sun)
	var we := WorldEnvironment.new()
	we.environment = Environment.new()
	we.environment.background_mode = Environment.BG_COLOR
	we.environment.background_color = Color(0.5, 0.6, 0.7)
	we.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	we.environment.ambient_light_color = Color(0.5, 0.6, 0.7)
	if args.has("pt"):
		ProjectSettings.set_setting("rendering/pathtracing/max_transparency_layers", int(args["pt"]))
		we.environment.pathtracing_enabled = not args.has("pt-late")
		we.environment.pathtracing_samples_per_pixel = 4
	add_child(we)
	var bed := 40.0 if args.has("deep") else 2.0
	_box(Vector3(400, 1, 400), Vector3(0, -bed - 0.5, 0), true) # the pool's floor and the ground round it
	_box(Vector3(400, 60 + bed, 1), Vector3(0, 20 - bed * 0.5, 90), false) # the wall
	var water := PhysXWaterSurface3D.new()
	water.domain_size = Vector2(16, 16)
	water.depth = bed
	water.caustics_enabled = not args.has("off")
	water.wave_cascades = int(args.get("cascades", "1"))
	water.foam_enabled = not args.has("no-foam")
	if args.has("storm"):
		water.wind_speed = 15.0
		water.fetch = 30000.0
	water.underwater_caustic_shafts = args.has("under") or args.has("deep")
	if args.has("beyond"):
		water.render_extent = 160.0
	add_child(water)
	var cam := Camera3D.new()
	add_child(cam)
	cam.make_current()
	if args.has("beyond"):
		await _dive_beyond(water, cam)
		return
	if args.has("wade"):
		await _wade(water, cam)
		return
	if args.has("under") or args.has("deep"):
		# One dive before it all: the underwater passes stay out of the picture until their shaders are compiled.
		cam.position = Vector3(0, -1.2, 6)
		for i in 30:
			await get_tree().process_frame
		while RenderingServer.get_rendering_not_ready_reasons() != 0:
			await get_tree().process_frame
	cam.look_at_from_position(Vector3(0, 2, 110), Vector3(0, 2, 0))
	var probe: Node3D = null
	if args.has("float"):
		probe = _floating_box(water)

	var out: String = args.get("out", "water_visible.png")
	for i in int(args.get("hidden", "20")):
		await get_tree().process_frame
		if args.has("always"):
			water.get_caustics_texture()
		if probe != null and i % 10 == 0:
			print("[water_visible] frame %d box at %.5f, awake: '%s'" % [i, probe.position.y, water.get_awake_reason()])
	print("[water_visible] behind the wall: ", "resting" if water.is_resting() else "awake (%s)" % water.get_awake_reason())
	await _shoot(out + ".hidden.png")
	print("[water_visible] past the wall")
	if args.has("pt-late"):
		we.environment.pathtracing_enabled = true
	if args.has("under"):
		cam.look_at_from_position(Vector3(0, -1.2, 6), Vector3(0, -0.6, 0))
	elif args.has("deep"):
		cam.look_at_from_position(Vector3(0, -25, 6), Vector3(0, -36, 0))
	else:
		cam.look_at_from_position(Vector3(0, 12, 14), Vector3(0, -1, 0))
	for i in int(args.get("shown", "1")) - 1:
		await get_tree().process_frame
	await _shoot(out)
	print("[water_visible] at the end: ", "resting" if water.is_resting() else "awake (%s)" % water.get_awake_reason())
	get_tree().quit()
