extends Node3D
# The water's caustics map is drawn only in a view that sees water it lights (RendererRD::VisibleDraws). A pool behind a
# wall: the camera looks at the wall, then jumps past it, and the still is that first frame with the pool in it.
#
#   godot --path docs/bench/water_visible --fixed-fps 30 -- [options]
#     --always     ask for the map (get_caustics_texture()), which draws it every step: the same still, bit for bit
#     --off        no caustics: the still must differ, or the test shows nothing
#     --msaa       4x MSAA
#     --pt[=N]     path traced with N transparency layers (0: the transparent pass runs after the trace)
#     --under      the camera goes under the water, with the caustics' shafts on (underwater_caustic_shafts)
#     --scale=S    3D resolution scale (1)
#     --hidden=N   frames behind the wall (20)
#     --shown=N    frames past it before the still (1)
#     --out=FILE   still (water_visible.png); FILE.hidden.png is the last frame behind the wall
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


func _shoot(path: String) -> void:
	await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("[water_visible] saved ", path)


func _run() -> void:
	if args.has("msaa"):
		get_viewport().msaa_3d = Viewport.MSAA_4X
	get_viewport().scaling_3d_scale = float(args.get("scale", "1"))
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
		we.environment.pathtracing_enabled = true
		we.environment.pathtracing_samples_per_pixel = 4
	add_child(we)
	_box(Vector3(400, 1, 400), Vector3(0, -2.5, 0), true) # the pool's floor and the ground round it
	_box(Vector3(400, 60, 1), Vector3(0, 20, 90), false) # the wall
	var water := PhysXWaterSurface3D.new()
	water.domain_size = Vector2(16, 16)
	water.depth = 2.0
	water.caustics_enabled = not args.has("off")
	water.underwater_caustic_shafts = args.has("under")
	add_child(water)
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 2, 110), Vector3(0, 2, 0))
	cam.make_current()

	var out: String = args.get("out", "water_visible.png")
	for i in int(args.get("hidden", "20")):
		await get_tree().process_frame
		if args.has("always"):
			water.get_caustics_texture()
	await _shoot(out + ".hidden.png")
	print("[water_visible] past the wall")
	if args.has("under"):
		cam.look_at_from_position(Vector3(0, -1.2, 6), Vector3(0, -0.6, 0))
	else:
		cam.look_at_from_position(Vector3(0, 12, 14), Vector3(0, -1, 0))
	for i in int(args.get("shown", "1")) - 1:
		await get_tree().process_frame
	await _shoot(out)
	get_tree().quit()
