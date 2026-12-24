extends Node3D
# The camera cut-out round the player (BaseMaterial3D.camera_cutout): in the hole, the view with the building in front
# has to be the view without it, pixel for pixel. Everything shown glows by itself, so the trace has no noise.
#
#   godot --path docs/bench/camera_cutout -- [options]
#     --raster      raster in place of the path tracer
#     --layers=N    slabs in the building (6: twelve surfaces along a ray)
#     --out=FILE    stills: FILE.png (building), FILE_open.png (none)
# Prints PASS or FAIL and quits with 1 on a FAIL. --resolution 641x361 checks an odd size.

const DISTANCE := 90.0 # an isometric game's: far off, a narrow or parallel view
const RADIUS := 4.0

var args := {}


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	_run.call_deferred()


func _box(size: Vector3, at: Vector3, color: Color, cut: bool) -> MeshInstance3D:
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color.BLACK
	mat.metallic_specular = 0.0
	mat.emission_enabled = true
	mat.emission = color
	mat.camera_cutout = cut
	var m := MeshInstance3D.new()
	m.mesh = BoxMesh.new()
	m.mesh.size = size
	m.position = at
	m.material_override = mat
	add_child(m)
	return m


func _still() -> Image:
	for i in 12:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


func _run() -> void:
	var we := WorldEnvironment.new()
	we.environment = Environment.new()
	we.environment.background_mode = Environment.BG_COLOR
	we.environment.background_color = Color.BLACK
	we.environment.pathtracing_enabled = not args.has("raster")
	we.environment.pathtracing_samples_per_pixel = 1
	add_child(we)
	# The player's floor: green tiles, and a blue sill a centimetre behind the building's lowest surface.
	for x in range(-4, 4):
		for z in range(-4, 4):
			_box(Vector3(2, 1, 2), Vector3(x * 2 + 1, -0.5, z * 2 + 1), Color(0.1, 0.6, 0.1) if (x + z) % 2 == 0 else Color(0.1, 0.35, 0.1), false)
	_box(Vector3(6, 0.1, 6), Vector3(3, 2.44, 3), Color(0.1, 0.1, 0.8), false)
	var building: Array[MeshInstance3D] = []
	for i in int(args.get("layers", "6")):
		building.push_back(_box(Vector3(14, 0.3, 14), Vector3(3, 2.65 + i * 0.5, 3), Color(0.9, 0.1, 0.1), true))
	var target := Vector3(0, 1, 0)
	RenderingServer.global_shader_parameter_set("camera_cutout", Vector4(target.x, target.y, target.z, RADIUS))
	RenderingServer.global_shader_parameter_set("camera_cutout_floor", 0.0)
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 10.0
	cam.far = 200.0
	add_child(cam)
	cam.look_at_from_position(target + Vector3(1, 0.9, 1).normalized() * DISTANCE, target)
	cam.make_current()

	var shown := await _still()
	for b in building:
		b.visible = false
	var open := await _still()
	var out: String = args.get("out", "camera_cutout")
	shown.save_png(out + ".png")
	open.save_png(out + "_open.png")
	# The hole is fully open to 0.7 of its radius, and down from where the building comes near the player's distance.
	var size := shown.get_size()
	var reach := 0.65 * RADIUS / cam.size * size.y
	var wrong := 0
	var count := 0
	for y in range(size.y * 2 / 5, size.y):
		for x in size.x:
			if Vector2(x + 0.5, y + 0.5).distance_to(Vector2(size) * 0.5) > reach:
				continue
			count += 1
			var d := shown.get_pixel(x, y) - open.get_pixel(x, y)
			if maxf(absf(d.r), maxf(absf(d.g), absf(d.b))) > 0.02:
				wrong += 1
	print("[camera_cutout] %s: %d of %d pixels in the hole differ from the open view (%s)" % ["PASS" if wrong == 0 else "FAIL", wrong, count, size])
	get_tree().quit(0 if wrong == 0 else 1)
