extends Node3D
# PhysXHair3D's screen LOD (lod_strands_per_pixel) against every strand: the same groom in one world per
# variant, all stepped and drawn in the same frames, so the pictures differ by the LOD alone.
#
# godot --path docs/bench/hair_lod --rendering-driver vulkan --fixed-fps 30 -- [options]
#   --groom=FILE.hair  a groom (metres, Y up; default: one grown on a sphere)
#   --width=ROOT,TIP   strand widths in metres (default 0.00008,0.00002, a MetaHuman groom's)
#   --lod=0,8,16       lod_strands_per_pixel of each variant; the first is the reference (0: every
#                      strand, no LOD at all; -1: only the distance LOD)
#   --px=12,24,48,96,192  sizes the hair is shown at, in pixels (its bounds' diagonal), through a long lens
#   --size=N           each variant's picture, N x N pixels (default 256)
#   --warm=N           frames the hair moves for first (default 20)
#   --out=PREFIX       saves PREFIX_<px>.png, the variants side by side
#   --nodeep, --nocast  no deep opacity maps, no shadows cast: which of them a difference comes from
#   --pt [--spp=N]     path traced, N samples a pixel (default 16)
#   --sweep[=N]        the hair grows (or shrinks) from the first to the last --px over N frames (default 60): the
#                      change from frame to frame of each variant, whose peaks would be a pop. --out saves
#                      PREFIX_change_<frame>.png where a strand count changed: the frame before above, that one below
#   --back             back to full detail after half a second at the smallest size: must match the variant that never left it
#   --cut[=N]          a camera cut from the first --px to the last and back, N frames (default 8) after each, and
#                      one that turns away: no frame may differ from the reference more than the settled ones do, and
#                      the turn may not change a count. --out saves PREFIX_cut_<frame>.png
#   --rules            checks what else sets the count, on the last --lod: a second viewport closer by, a stretched 2D
#                      size, hair behind the camera, and simulating switched off. PASS or FAIL for each. With --pt too
#   --heads=N          N heads in each picture (default 1), to see them change count one after the other
#   --strands=N        strands of the grown groom (default 60000)
# Prints HAIR_LOD px, variant, strands drawn, dB against the reference, and the mean colour of both.
var args := {}
var views: Array[SubViewport] = []
var cams: Array[Camera3D] = []
var hairs: Array[PhysXHair3D] = [] # the first head of each variant
var heads: Array[Array] = [] # and all of them
var lods := PackedFloat32Array()
var centre := Vector3()
var diag := 1.0
const DIRECTION := Vector3(0.5, 0.45, 0.8) # from the hair to the camera
const FOV := 2.0 # a long lens, as a game seen from high above


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	lods = PackedFloat32Array(Array(args.get("lod", "0,8,16").split_floats(",")))
	var g := HairGroom.new()
	if args.has("groom"):
		if g.load_hair_file(args["groom"], 1.0, false) != OK:
			push_error("cannot load " + args["groom"])
			get_tree().quit(1)
			return
	else:
		var head := SphereMesh.new()
		head.radius = 0.1
		head.height = 0.22
		g.grow_on_mesh(head, 0, int(args.get("strands", "60000")), 0.12, 16, null, Vector3(0, 0.11, -0.03), 0.8, 0.8, 0.01, 9.0, 0.02, 11)
	var box := AABB(g.points[0], Vector3())
	for p in g.points:
		box = box.expand(p)
	centre = box.get_center()
	diag = box.size.length()
	var n := int(args.get("size", "256"))
	for l in lods:
		_world(g, box, l, n)
	_run()


func _world(g: HairGroom, box: AABB, lod: float, n: int) -> void:
	var v := SubViewport.new()
	v.own_world_3d = true
	v.size = Vector2i(n, n)
	v.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(v)
	var e := Environment.new()
	e.background_mode = Environment.BG_COLOR
	e.background_color = Color(0.35, 0.4, 0.45)
	e.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	e.ambient_light_color = Color(0.6, 0.7, 0.8)
	e.ambient_light_energy = 0.5
	e.pathtracing_enabled = args.has("pt")
	e.pathtracing_samples_per_pixel = int(args.get("spp", "16"))
	var we := WorldEnvironment.new()
	we.environment = e
	v.add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, -40, 0)
	sun.shadow_enabled = true
	v.add_child(sun)
	var all: Array = []
	var n_heads := maxi(int(args.get("heads", "1")), 1)
	var side := int(ceil(sqrt(n_heads)))
	var facing := Basis.looking_at(-DIRECTION.normalized())
	for k in n_heads:
		var at := Node3D.new()
		at.position = facing * Vector3(k % side - 0.5 * (side - 1), k / side - 0.5 * (side - 1), 0) * diag
		v.add_child(at)
		all.append(_head(at, g, box, lod))
	heads.append(all)
	var c := Camera3D.new()
	c.far = 2000.0
	c.fov = FOV
	v.add_child(c)
	c.look_at_from_position(centre + DIRECTION.normalized(), centre)
	views.append(v)
	cams.append(c)
	hairs.append(all[0])


func _head(at: Node3D, g: HairGroom, box: AABB, lod: float) -> PhysXHair3D:
	# The head under it, a little inside the roots.
	var m := MeshInstance3D.new()
	var s := SphereMesh.new()
	s.radius = 0.5
	s.height = 1.0
	m.mesh = s
	m.scale = box.size * 0.86
	m.position = centre - Vector3(0, box.size.y * 0.06, 0)
	var skin := StandardMaterial3D.new()
	skin.albedo_color = Color(0.8, 0.6, 0.5)
	m.material_override = skin
	at.add_child(m)
	var h := PhysXHair3D.new()
	h.groom = g
	var w: PackedFloat64Array = args.get("width", "0.00008,0.00002").split_floats(",")
	h.root_width = w[0]
	h.tip_width = w[1]
	h.melanin = float(args.get("melanin", "0.9"))
	h.deep_shadows = not args.has("nodeep")
	h.cast_hair_shadows = not args.has("nocast")
	h.lod_enabled = lod != 0.0
	h.lod_strands_per_pixel = maxf(lod, 0.0)
	h.wind = Vector3(4.0, 0.3, 1.0)
	h.collision_spheres = PackedVector4Array([Vector4(centre.x, centre.y, centre.z, 0.4 * minf(box.size.x, box.size.z))])
	at.add_child(h)
	return h


func _zoom(px: float) -> void:
	# The hair's diagonal covers px pixels of the picture.
	for i in cams.size():
		var back := cams[i].global_transform.basis.z
		cams[i].position = centre + back * (0.5 * diag * views[i].size.y / px / tan(deg_to_rad(0.5 * FOV)))


func _frames(n: int) -> void:
	for i in n:
		await RenderingServer.frame_post_draw


func _shots() -> Array[Image]:
	var out: Array[Image] = []
	for v in views:
		var im := v.get_texture().get_image()
		im.convert(Image.FORMAT_RGB8)
		out.append(im)
	return out


func _counts() -> PackedInt32Array:
	var out := PackedInt32Array()
	for h in hairs:
		out.append(h.get_drawn_strand_count())
	return out


func _mse(a: Image, b: Image) -> float:
	return float(a.compute_image_metrics(b, false)["mean_squared"])


func _db(a: Image, b: Image) -> float:
	var e := _mse(a, b)
	return 99.0 if e <= 0.0 else 10.0 * log(65025.0 / e) / log(10.0)


func _mean(im: Image) -> Color:
	var d := im.get_data()
	var sum := Vector3()
	for i in range(0, d.size(), 3):
		sum += Vector3(d[i], d[i + 1], d[i + 2])
	sum /= d.size() / 3.0
	return Color(sum.x, sum.y, sum.z)


func _run() -> void:
	var sizes: PackedFloat64Array = args.get("px", "12,24,48,96,192").split_floats(",")
	_zoom(sizes[0])
	if args.has("pt"):
		# The path tracer's pipelines, built on the way. Hair that moves every frame always has geometry waiting.
		for i in 600:
			await RenderingServer.frame_post_draw
			if i > 2 and RenderingServer.get_rendering_not_ready_reasons() & ~RenderingServer.RENDERING_NOT_READY_RT_STALE_GEOMETRY == 0:
				break
	await _frames(int(args.get("warm", "20")))
	if args.has("rules"):
		await _rules()
	elif args.has("sweep"):
		var last := _shots()
		var steps := maxi(int(args["sweep"]), 1) if args["sweep"] != "" else 60
		var count := _counts()
		for f in steps + 1:
			_zoom(sizes[0] * pow(sizes[sizes.size() - 1] / sizes[0], float(f) / steps))
			await _frames(1)
			var now := _shots()
			var line := "HAIR_SWEEP %d" % f
			for i in views.size():
				line += " | %s: %d strands, step %.2f, off the reference %.2f" % [lods[i], hairs[i].get_drawn_strand_count(), sqrt(_mse(now[i], last[i])), sqrt(_mse(now[i], now[0]))]
			print(line)
			if _counts() != count and args.has("out"):
				count = _counts()
				var n := now[0].get_width()
				var sheet := Image.create(n * now.size(), n * 2, false, Image.FORMAT_RGB8)
				for i in now.size():
					sheet.blit_rect(last[i], Rect2i(0, 0, n, n), Vector2i(n * i, 0))
					sheet.blit_rect(now[i], Rect2i(0, 0, n, n), Vector2i(n * i, n))
				sheet.save_png("%s_change_%d.png" % [args["out"], f])
			last = now
	elif args.has("cut"):
		var after := int(args["cut"]) if args["cut"] != "" else 8
		await _frames(after - 1)
		for leg in 4:
			if leg == 3:
				for c in cams:
					c.rotate_y(PI)
			else:
				_zoom(sizes[sizes.size() - 1] if leg == 1 else sizes[0])
			for f in 1 if leg == 0 else after:
				await _frames(1)
				var im := _shots()
				var line := "HAIR_CUT %s %d" % [["before", "closer", "away", "turned"][leg], f]
				for i in views.size():
					line += " | %s: %s strands, %.1f dB" % [lods[i], heads[i].map(func(h): return h.get_drawn_strand_count()), _db(im[0], im[i])]
				print(line)
				if args.has("out"):
					var n := im[0].get_width()
					var sheet := Image.create(n * im.size(), n, false, Image.FORMAT_RGB8)
					for i in im.size():
						sheet.blit_rect(im[i], Rect2i(0, 0, n, n), Vector2i(n * i, 0))
					sheet.save_png("%s_cut_%02d.png" % [args["out"], maxi(leg - 1, 0) * after + f + mini(leg, 1)])
	elif args.has("back"):
		_zoom(sizes[0])
		await _frames(15)
		for i in views.size():
			hairs[i].lod_enabled = false
		_zoom(sizes[sizes.size() - 1])
		for f in 4:
			await _frames(1)
			var im := _shots()
			for i in range(1, views.size()):
				print("HAIR_BACK frame %d, %s: %.1f dB against the hair that kept every strand" % [f, lods[i], _db(im[0], im[i])])
	else:
		for px in sizes:
			_zoom(px)
			await _frames(2)
			var im := _shots()
			var n := im[0].get_width()
			var sheet := Image.create(n * im.size(), n, false, Image.FORMAT_RGB8)
			for i in im.size():
				sheet.blit_rect(im[i], Rect2i(0, 0, n, n), Vector2i(n * i, 0))
				# The hair's own square, so the size on screen doesn't thin the difference out.
				var q := mini(n, int(ceil(px)) + 4)
				var r := Rect2i((n - q) / 2, (n - q) / 2, q, q)
				var a := im[0].get_region(r)
				var b := im[i].get_region(r)
				var ma := _mean(a)
				var mb := _mean(b)
				print("HAIR_LOD %d px, %s: %d strands%s, %.1f dB, mean %.1f %.1f %.1f against %.1f %.1f %.1f" % [px, lods[i], hairs[i].get_drawn_strand_count(), " (clumps alone)" if hairs[i].is_drawing_cards() else "", _db(a, b), mb.r, mb.g, mb.b, ma.r, ma.g, ma.b])
			if args.has("out"):
				sheet.save_png("%s_%d.png" % [args["out"], px])
	get_tree().quit()


func _check(ok: bool, what: String) -> void:
	print("HAIR_RULES %s: %s" % ["PASS" if ok else "FAIL", what])


# The strands drawn once a change of the view has reached them.
func _count() -> int:
	await _frames(3)
	return hairs[-1].get_drawn_strand_count()


func _rules() -> void:
	var hair := hairs[-1]
	var view := views[-1]
	var cam := cams[-1]
	_zoom(96)
	var near: int = await _count()
	var start := _shots()
	var full := _db(start[0], start[-1]) # path traced both are full here: two such pictures differ by the noise
	_zoom(24)
	var far: int = await _count()
	# The path tracer's few steps may have it full at 96 pixels already.
	_check(far < near and (near < hair.groom.get_strand_count() or args.has("pt")), "%d strands at 24 pixels, %d at 96" % [far, near])

	var second := SubViewport.new()
	second.world_3d = view.find_world_3d()
	second.size = view.size
	second.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(second)
	var close := Camera3D.new()
	close.far = cam.far
	close.fov = FOV
	second.add_child(close)
	close.global_transform = cam.global_transform
	close.position = centre + cam.global_transform.basis.z * (0.5 * diag * view.size.y / 96.0 / tan(deg_to_rad(0.5 * FOV)))
	var with_second: int = await _count()
	_check(with_second == near, "%d with a second view of it at 96 pixels" % with_second)
	second.queue_free()
	var after: int = await _count()
	_check(after == far, "%d with that view gone" % after)

	_zoom(96)
	view.size_2d_override = view.size / 2
	view.size_2d_override_stretch = true
	var stretched: int = await _count()
	_check(stretched == near, "%d at 96 pixels with a 2D size of half the picture's" % stretched)
	view.size_2d_override = Vector2i()
	view.size_2d_override_stretch = false

	cam.rotate_object_local(Vector3.UP, PI)
	var behind: int = await _count()
	_check(behind <= near * 1.01, "%d behind the camera" % behind) # the view's corner, a rounding away
	cam.rotate_object_local(Vector3.UP, PI)

	_zoom(24)
	await _frames(3)
	for h in hairs:
		h.simulating = false
	var held: int = await _count()
	_check(held == hair.groom.get_strand_count(), "%d with simulating off" % held)
	_zoom(96)
	await _frames(2)
	var im := _shots()
	await _frames(5)
	var later := _shots()
	var noise := _db(im[0], later[0])
	var still := _db(im[-1], later[-1])
	_check(still >= noise - 0.5, "held hair stays still (%.1f dB between two frames, the reference %.1f)" % [still, noise])
	var least := full - 1.0 if args.has("pt") and near == hair.groom.get_strand_count() else 40.0
	_check(_db(im[0], im[-1]) > least, "%.1f dB from the hair that always had every strand, at least %.1f" % [_db(im[0], im[-1]), least])
	for h in hairs:
		h.simulating = true
	var again: int = await _count()
	_check(again == near, "%d simulating again" % again)
