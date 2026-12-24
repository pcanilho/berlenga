extends Node3D
# Glowing surfaces as lights, their points drawn ahead of the trace (rendering/pathtracing/emissive_light_pool) or at each
# hit: a night street whose only light is its windows, signs, tubes and lamps. The mean light has to be the same.
#
#   godot --path docs/bench/emissive_pool -- [options]
#     --pool=0|1    writes the setting to override.cfg and quits: it is read at start-up
#     --spp=N       samples a pixel (32)
#     --frames=N    frames averaged (16)
#     --joined      only one mesh glows: strips along the street and their finely divided end caps
#     --dense       with --joined: caps of 28,800 triangles
#     --cache       leaves the radiance cache on (off: every bounce is traced, the mean is exact)
#     --out=FILE    the average, FILE.exr and FILE.png
#     --ref=FILE    compares it with this .exr: mean light of each of 8x4 blocks, and the noise of a single frame
# Prints PASS when no block's light is further off than its noise explains.

var args := {}
var rng := RandomNumberGenerator.new()


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	if args.has("pool"):
		var f := FileAccess.open("res://override.cfg", FileAccess.WRITE)
		f.store_string("[rendering]\npathtracing/emissive_light_pool=%s\n" % ("true" if args["pool"] == "1" else "false"))
		f.close()
		get_tree().quit()
		return
	if not args.has("cache"):
		ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", false)
	_run.call_deferred()


func _add(mesh: Mesh, at: Vector3, turn: Vector3, mat: Material) -> MeshInstance3D:
	var m := MeshInstance3D.new()
	m.mesh = mesh
	m.position = at
	m.rotation = turn
	m.material_override = mat
	add_child(m)
	return m


func _box(size: Vector3) -> BoxMesh:
	var b := BoxMesh.new()
	b.size = size
	return b


func _glow(color: Color, energy: float, tex: Texture2D = null) -> StandardMaterial3D:
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.2, 0.2, 0.2)
	mat.emission_enabled = true
	mat.emission = color
	mat.emission_energy_multiplier = energy
	if tex:
		mat.emission_texture = tex
		mat.emission_operator = BaseMaterial3D.EMISSION_OP_MULTIPLY
	return mat


func _street() -> void:
	rng.seed = 7
	var grey := StandardMaterial3D.new()
	grey.albedo_color = Color(0.5, 0.48, 0.45)
	_add(_box(Vector3(40, 1, 60)), Vector3(0, -0.5, -20), Vector3.ZERO, grey)
	# A window front: lit and dark panes in one texture.
	var img := Image.create(16, 16, false, Image.FORMAT_RGB8)
	for y in 16:
		for x in 16:
			var lit := (x / 4 * 7 + y / 4 * 5) % 3 == 0 and x % 4 != 0 and y % 4 != 0
			img.set_pixel(x, y, Color(1.0, 0.7, 0.35) if lit else Color.BLACK)
	var panes := ImageTexture.create_from_image(img)
	for side: float in [-1.0, 1.0]:
		for i in 6:
			_add(_box(Vector3(4, 12, 7)), Vector3(side * 8, 6, -i * 8.0), Vector3.ZERO, grey)
			var q := QuadMesh.new()
			q.size = Vector2(6, 9)
			_add(q, Vector3(side * 5.95, 6, -i * 8.0), Vector3(0, -side * PI / 2, 0), _glow(Color.WHITE, 2.0, panes))
			# Signs: plain, both sides lit, tubes and lamps with curved normals.
			var sign := QuadMesh.new()
			sign.size = Vector2(1.2, 0.8)
			var neon := _glow(Color.from_hsv(rng.randf(), 0.9, 1.0), 12.0)
			neon.cull_mode = BaseMaterial3D.CULL_DISABLED
			_add(sign, Vector3(side * 5.2, 3.2, -i * 8.0 + 3.8), Vector3.ZERO, neon)
			var tube := CylinderMesh.new()
			tube.top_radius = 0.05
			tube.bottom_radius = 0.05
			tube.height = 2.0
			_add(tube, Vector3(side * 5.6, 2.6, -i * 8.0 - 2.0), Vector3(0.0, 0.0, 0.7), _glow(Color(0.3, 0.6, 1.0), 30.0))
			var lamp := SphereMesh.new()
			lamp.radius = 0.15
			lamp.height = 0.3
			_add(lamp, Vector3(side * 4.0, 4.5, -i * 8.0), Vector3.ZERO, _glow(Color(1.0, 0.8, 0.5), 60.0))
	# Emission mapped in object space on a turned box, and through the second UV set.
	var tri := _glow(Color.WHITE, 6.0, panes)
	tri.uv1_triplanar = true
	tri.uv1_scale = Vector3(0.7, 0.7, 0.7)
	_add(_box(Vector3(1.6, 1.6, 1.6)), Vector3(-2.2, 1.0, -5.0), Vector3(0.3, 0.6, 0.1), tri)
	var tri2 := _glow(Color(0.4, 1.0, 0.5), 6.0, panes)
	tri2.emission_on_uv2 = true
	tri2.uv2_triplanar = true
	_add(_box(Vector3(1.2, 1.2, 1.2)), Vector3(2.4, 0.7, -4.0), Vector3(0.2, 1.0, 0.0), tri2)
	var ball := SphereMesh.new()
	_add(ball, Vector3(0.4, 0.5, -3.2), Vector3.ZERO, grey)


# A carriage's light strips joined into one mesh: 12 long strips of 2 triangles, and on each end a small cap of 200.
func _joined() -> void:
	var grey := StandardMaterial3D.new()
	grey.albedo_color = Color(0.5, 0.48, 0.45)
	_add(_box(Vector3(4, 0.2, 40)), Vector3(0, -0.1, -14), Vector3.ZERO, grey)
	_add(_box(Vector3(0.2, 3, 40)), Vector3(-2, 1.5, -14), Vector3.ZERO, grey)
	_add(_box(Vector3(0.2, 3, 40)), Vector3(2, 1.5, -14), Vector3.ZERO, grey)
	_add(_box(Vector3(4, 0.2, 40)), Vector3(0, 3.1, -14), Vector3.ZERO, grey)
	var ball := SphereMesh.new()
	_add(ball, Vector3(0.4, 0.5, -1.0), Vector3.ZERO, grey)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for i in 12:
		var at := Vector3(-0.8 if i % 2 == 0 else 0.8, 2.95, -(i / 2) * 5.0)
		var strip := PlaneMesh.new()
		strip.size = Vector2(0.15, 4.0)
		st.append_from(strip, 0, Transform3D(Basis(Vector3.RIGHT, PI), at))
		var cap := PlaneMesh.new()
		cap.size = Vector2(0.02, 0.02)
		cap.subdivide_width = 119 if args.has("dense") else 9 # dense: 691,000 triangles, more than one a bin
		cap.subdivide_depth = cap.subdivide_width
		for end: float in [-2.05, 2.05]:
			st.append_from(cap, 0, Transform3D(Basis(Vector3.RIGHT, PI), at + Vector3(0, 0, end)))
	_add(st.commit(), Vector3.ZERO, Vector3.ZERO, _glow(Color(1.0, 0.95, 0.85), 4.0))


func _run() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = int(args.get("spp", "32"))
	env.pathtracing_max_bounces = 3
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	if args.has("joined"):
		_joined()
	else:
		_street()
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0.5, 2.2, 3.5), Vector3(0, 1.8, -8))
	cam.make_current()
	for i in 10:
		await get_tree().process_frame
	var sum: PackedFloat32Array
	var squares := PackedFloat32Array()
	var size := Vector2i()
	var frames := int(args.get("frames", "16"))
	var blocks: Array[PackedVector3Array] = [] # each frame's
	for f in frames:
		await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		img.convert(Image.FORMAT_RGBF)
		size = img.get_size()
		var d := img.get_data().to_float32_array()
		if sum.is_empty():
			sum.resize(d.size())
			squares.resize(d.size())
		for i in d.size():
			sum[i] += d[i]
			squares[i] += d[i] * d[i]
		blocks.push_back(_blocks(d, size))
		await get_tree().process_frame
	var variance := 0.0
	for i in sum.size():
		sum[i] /= frames
		variance += maxf(squares[i] / frames - sum[i] * sum[i], 0.0) * frames / maxf(frames - 1.0, 1.0)
	var mean := Image.create_from_data(size.x, size.y, false, Image.FORMAT_RGBF, sum.to_byte_array())
	print("[emissive_pool] pool %s, a frame's noise %.5f, mean light %s" % [ProjectSettings.get_setting_with_override("rendering/pathtracing/emissive_light_pool"), sqrt(variance / sum.size()), _mean(_blocks(sum, size))])
	# Flicker: how much a whole block's light changes from frame to frame.
	var flicker := 0.0
	var all := _blocks(sum, size)
	for b in all.size():
		var v := 0.0
		for f in frames:
			v += (blocks[f][b] - all[b]).length_squared()
		flicker = maxf(flicker, sqrt(v / maxf(frames - 1.0, 1.0)) / maxf(all[b].length(), 1e-6))
	print("[emissive_pool] the worst block's light changes by %.2f%% between frames" % (flicker * 100.0))
	if args.has("out"):
		mean.save_exr(args["out"] + ".exr")
		mean.convert(Image.FORMAT_RGB8)
		mean.linear_to_srgb()
		mean.save_png(args["out"] + ".png")
	var failed := false
	if args.has("ref"):
		var ref := Image.load_from_file(args["ref"])
		ref.convert(Image.FORMAT_RGBF)
		var r := _blocks(ref.get_data().to_float32_array(), size)
		var worst := 0.0
		for b in all.size():
			worst = maxf(worst, (all[b] - r[b]).length() / maxf(r[b].length(), 1e-6))
		var allowed := maxf(4.0 * flicker * sqrt(2.0 / frames), 0.003)
		failed = worst > allowed
		print("[emissive_pool] %s: the worst block is %.2f%% off, %.2f%% allowed" % ["FAIL" if failed else "PASS", worst * 100.0, allowed * 100.0])
	get_tree().quit(1 if failed else 0)


func _blocks(d: PackedFloat32Array, size: Vector2i) -> PackedVector3Array:
	var r := PackedVector3Array()
	r.resize(32)
	var n := PackedInt32Array()
	n.resize(32)
	for y in size.y:
		for x in size.x:
			var b := y * 4 / size.y * 8 + x * 8 / size.x
			var i := (y * size.x + x) * 3
			r[b] += Vector3(d[i], d[i + 1], d[i + 2])
			n[b] += 1
	for b in 32:
		r[b] /= maxf(n[b], 1.0)
	return r


func _mean(p: PackedVector3Array) -> Vector3:
	var s := Vector3()
	for v in p:
		s += v
	return s / p.size()
