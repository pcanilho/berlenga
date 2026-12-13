extends Node3D
# WorldPartition3D on the HLOD bench's town (docs/ideas/world-partition.md): each house an actor (its mesh and a
# static body), lamp posts as one MultiMesh per 128 m tile. The town is partitioned into cells under user://, then
# the camera flies a fixed path across it; every --every frames a shot is saved. Run it once streamed and once with
# every cell resident (--resident) on the same path and compare the shots (tools: compare_shots.py beside this file).
# Use --fixed-fps so the path is the same in both runs.
#
#   godot --path docs/bench/world_partition --rendering-driver vulkan --fixed-fps 30 -- [options]
#     --houses=N        houses (4000)
#     --town=M          side of the square town in metres (2000)
#     --unique          every house its own mesh (default: 8 shared kinds)
#     --res=WxH         (640x360)
#     --speed=M         camera speed in m/s along the path (30)
#     --height=M        camera height (20)
#     --path=M          path length (3000): from (-M/2, h, 60) to (+M/2, h, 60), looking along it and down a little
#     --every=N         shot every N frames (60); --out=prefix (wp): prefix_<mode>_<frame>.png
#     --resident        streaming off: every cell loaded (the reference run)
#     --plain           not partitioned at all (HLOD3D bake only): the second reference
#     --budget=US       frame_budget_usec (1500); --lead=S lead_time (2); --max-loading=N (4)
#     --teleport        after the path, jump 1.5 km and count the frames until every needed cell is in
#     --cell-path=DIR   (user://wp_cells)
#     --keep=N          HLOD3D.keep_instanced (16); 0 hangs shared kinds on level 0 too
#     --pt              path traced at 1 sample: logs the BLAS builds and triangles built per frame (the switch cost)
#     --trees=N         also N trees (one species' far mesh) as actors: their impostors (HLOD3D.impostors) must
#                       stream with the cells like the rest (0); --impostors=0 merges them instead
#     --levels=N        HLOD3D.levels (2)
#     --node-cells      fast_geometry off: static actors stay nodes
#     --resident-stand-ins  stream_stand_ins off: every stand-in level stays loaded
#     --no-occluders    HLOD3D.occluders off (no baked occluder cells)
#     --trimesh         houses collide with their own mesh (ConcavePolygonShape3D) instead of a box
#     --distinct        with --trimesh: every house's collision faces different content (nothing shared, every one cooked)
#   Physics engine: the project's default; to run on PhysX put [physics] 3d/physics_engine="PhysX" in override.cfg
#     --occluder-distance=M  WorldPartition3D.occluder_distance (2048); 0 keeps every occluder loaded

var args := {}
var wp: WorldPartition3D
var cam: Camera3D


func _log(s: String) -> void:
	print("[wp] ", s)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	_run.call_deferred()


func _mat(color: Color, noise_seed: int, cutout := false) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	var t := NoiseTexture2D.new()
	t.width = 256
	t.height = 256
	t.seamless = true
	var n := FastNoiseLite.new()
	n.seed = noise_seed
	n.frequency = 0.05
	t.noise = n
	if cutout:
		# Slats: alpha from the noise, cut at half.
		var g := Gradient.new()
		g.set_color(0, Color(1, 1, 1, 0))
		g.set_color(1, Color(1, 1, 1, 1))
		t.color_ramp = g
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
		m.alpha_scissor_threshold = 0.5
		m.cull_mode = BaseMaterial3D.CULL_DISABLED
	m.albedo_texture = t
	m.uv1_scale = Vector3(2, 2, 2)
	m.roughness = 0.9
	return m


# A primitive's arrays, moved by p_xform, into p_tool.
func _add(tool: SurfaceTool, prim: PrimitiveMesh, xform: Transform3D) -> void:
	var a := prim.get_mesh_arrays()
	var v: PackedVector3Array = a[Mesh.ARRAY_VERTEX]
	var nn: PackedVector3Array = a[Mesh.ARRAY_NORMAL]
	var uv: PackedVector2Array = a[Mesh.ARRAY_TEX_UV]
	var idx: PackedInt32Array = a[Mesh.ARRAY_INDEX]
	var tmp := SurfaceTool.new()
	tmp.begin(Mesh.PRIMITIVE_TRIANGLES)
	for i in v.size():
		tmp.set_normal(xform.basis * nn[i])
		tmp.set_uv(uv[i])
		tmp.add_vertex(xform * v[i])
	for i in idx:
		tmp.add_index(i)
	tool.append_from(tmp.commit(), 0, Transform3D())


# A house: walls (subdivided, as real walls are cut by openings), a gable roof, a chimney, windows; some with a fence.
func _house(w: float, d: float, h: float, mats: Array, fence: bool) -> ArrayMesh:
	var walls := SurfaceTool.new()
	walls.begin(Mesh.PRIMITIVE_TRIANGLES)
	var box := BoxMesh.new()
	box.size = Vector3(w, h, d)
	box.subdivide_width = 6
	box.subdivide_height = 4
	box.subdivide_depth = 6
	_add(walls, box, Transform3D(Basis(), Vector3(0, h * 0.5, 0)))
	var chimney := BoxMesh.new()
	chimney.size = Vector3(0.8, 2.5, 0.8)
	_add(walls, chimney, Transform3D(Basis(), Vector3(w * 0.25, h + 1.6, d * 0.2)))
	var roof := SurfaceTool.new()
	roof.begin(Mesh.PRIMITIVE_TRIANGLES)
	var prism := PrismMesh.new()
	prism.size = Vector3(w + 0.6, h * 0.45, d + 0.6)
	prism.subdivide_width = 4
	prism.subdivide_depth = 4
	_add(roof, prism, Transform3D(Basis(), Vector3(0, h + h * 0.225, 0)))
	var glass := SurfaceTool.new()
	glass.begin(Mesh.PRIMITIVE_TRIANGLES)
	var win := BoxMesh.new()
	win.size = Vector3(1.0, 1.3, 0.1)
	for fl in int(h / 3.0):
		for k in int(w / 2.5):
			var x := -w * 0.5 + 1.25 + k * 2.5
			_add(glass, win, Transform3D(Basis(), Vector3(x, 1.6 + fl * 3.0, d * 0.5 + 0.02)))
			_add(glass, win, Transform3D(Basis(), Vector3(x, 1.6 + fl * 3.0, -d * 0.5 - 0.02)))
	var mesh := ArrayMesh.new()
	for pair in [[walls, mats[0]], [roof, mats[1]], [glass, mats[2]]]:
		var st: SurfaceTool = pair[0]
		st.generate_tangents()
		st.commit(mesh)
		mesh.surface_set_material(mesh.get_surface_count() - 1, pair[1])
	if fence:
		var f := SurfaceTool.new()
		f.begin(Mesh.PRIMITIVE_TRIANGLES)
		var q := QuadMesh.new()
		q.size = Vector2(w + 4.0, 1.2)
		_add(f, q, Transform3D(Basis(), Vector3(0, 0.6, d * 0.5 + 2.0)))
		f.generate_tangents()
		f.commit(mesh)
		mesh.surface_set_material(mesh.get_surface_count() - 1, mats[3])
	return mesh


func _build_town() -> void:
	var n := int(args.get("houses", "4000"))
	var side := float(args.get("town", "2000"))
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var walls := [_mat(Color(0.82, 0.76, 0.66), 1), _mat(Color(0.7, 0.55, 0.45), 2), _mat(Color(0.9, 0.9, 0.86), 3)]
	var roofs := [_mat(Color(0.55, 0.22, 0.16), 4), _mat(Color(0.3, 0.3, 0.33), 5)]
	var glass := _mat(Color(0.15, 0.18, 0.22), 6)
	var fence := _mat(Color(0.45, 0.33, 0.22), 8, true)
	var kinds: Array[ArrayMesh] = []
	for k in 8:
		kinds.append(_house(rng.randf_range(7, 14), rng.randf_range(7, 12), rng.randf_range(5, 11), [walls[k % 3], roofs[k % 2], glass, fence], k % 4 == 3))
	wp = WorldPartition3D.new()
	wp.name = "Town"
	wp.cell_path = args.get("cell-path", "user://wp_cells")
	wp.frame_budget_usec = int(args.get("budget", "1500"))
	wp.lead_time = float(args.get("lead", "2"))
	wp.max_loading_cells = int(args.get("max-loading", "4"))
	wp.streaming = not args.has("resident")
	wp.keep_instanced = int(args.get("keep", "16"))
	wp.impostors = args.get("impostors", "1") != "0"
	if args.has("levels"):
		wp.levels = int(args["levels"])
	if args.has("node-cells"):
		wp.fast_geometry = false
	if args.has("resident-stand-ins"):
		wp.stream_stand_ins = false
	if args.has("no-occluders"):
		wp.occluders = false
	if args.has("occluder-distance"):
		wp.occluder_distance = float(args["occluder-distance"])
	if args.has("no-pt-cells"):
		wp.path_tracing_cells = false
	add_child(wp)
	var box := BoxShape3D.new()
	box.size = Vector3(10, 8, 10)
	var trimesh := args.has("trimesh") # mesh collision (ConcavePolygonShape3D) from each house's own mesh
	var kind_shapes := {}
	for i in n:
		var house := Node3D.new()
		house.name = "House%d" % i
		var m := MeshInstance3D.new()
		var k := rng.randi() % kinds.size()
		m.mesh = kinds[k].duplicate() if args.has("unique") else kinds[k]
		house.position = Vector3(rng.randf_range(-side * 0.5, side * 0.5), 0.0, rng.randf_range(-side * 0.5, side * 0.5))
		house.rotation.y = rng.randf() * TAU
		house.add_child(m)
		var body := StaticBody3D.new()
		var shape := CollisionShape3D.new()
		if trimesh:
			if args.has("distinct"):
				# Every house's collision different content (a 0.01% scale step each), so nothing is shared by content
				var faces := m.mesh.get_faces()
				var f := 1.0 + 0.0001 * i
				for j in faces.size():
					faces[j] *= f
				var cs := ConcavePolygonShape3D.new()
				cs.set_faces(faces)
				shape.shape = cs
			elif args.has("unique"):
				shape.shape = m.mesh.create_trimesh_shape()
			else:
				if not kind_shapes.has(k):
					kind_shapes[k] = kinds[k].create_trimesh_shape()
				shape.shape = kind_shapes[k]
		else:
			shape.shape = box
			shape.position.y = 4.0
		body.add_child(shape)
		house.add_child(body)
		wp.add_child(house)
	var post := CylinderMesh.new()
	post.top_radius = 0.08
	post.bottom_radius = 0.12
	post.height = 5.0
	post.radial_segments = 8
	post.material = _mat(Color(0.2, 0.2, 0.2), 9)
	var lamp_tile := float(args.get("lamp-tile", "128"))
	var tiles := int(ceil(side / lamp_tile))
	for tx in tiles:
		for tz in tiles:
			var mm := MultiMesh.new()
			mm.transform_format = MultiMesh.TRANSFORM_3D
			mm.mesh = post
			mm.instance_count = 24
			for j in 24:
				mm.set_instance_transform(j, Transform3D(Basis(), Vector3(rng.randf_range(0, lamp_tile), 2.5, rng.randf_range(0, lamp_tile))))
			var mmi := MultiMeshInstance3D.new()
			mmi.multimesh = mm
			mmi.position = Vector3(-side * 0.5 + tx * lamp_tile, 0, -side * 0.5 + tz * lamp_tile)
			wp.add_child(mmi)
	var trees := int(args.get("trees", "0"))
	if trees > 0:
		var g := TreeGenerator.new()
		g.preset = 0
		g.seed = 100
		g.near_leaf_range = 30.0
		var tree_mesh: Mesh = TreeGenerator.get_living_meshes(g.make_species(false, 1))[0]
		for i in trees:
			var tree := Node3D.new()
			tree.name = "Tree%d" % i
			tree.position = Vector3(rng.randf_range(-side * 0.5, side * 0.5), 0.0, rng.randf_range(-side * 0.5, side * 0.5))
			tree.rotation.y = rng.randf() * TAU
			var tm := MeshInstance3D.new()
			tm.mesh = tree_mesh
			tree.add_child(tm)
			wp.add_child(tree)
	_log("town: %d houses, %d lamp tiles over %.0f m" % [n, tiles * tiles, side])


func _env() -> void:
	var res: PackedStringArray = args.get("res", "640x360").split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(40000, 40000)
	ground.mesh = plane
	ground.material_override = _mat(Color(0.35, 0.42, 0.28), 10)
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 150, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 8000.0
	add_child(sun)
	var env := WorldEnvironment.new()
	var e := Environment.new()
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	e.background_mode = Environment.BG_SKY
	e.sky = sky
	e.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	e.tonemap_mode = Environment.TONE_MAPPER_AGX
	if args.has("pt"):
		e.pathtracing_enabled = true
		ProjectSettings.set_setting("rendering/pathtracing/samples_per_pixel", 1)
	env.environment = e
	add_child(env)
	cam = Camera3D.new()
	cam.fov = 60.0
	cam.far = 30000.0
	add_child(cam)


func _place(t: float) -> void:
	var half := float(args.get("path", "3000")) * 0.5
	var h := float(args.get("height", "20"))
	var x := -half + t
	cam.position = Vector3(x, h, 60.0)
	cam.look_at(Vector3(x + 100.0, h * 0.5, 60.0))


func _stats_line(tag: String) -> String:
	var st := wp.get_streaming_stats() if not args.has("plain") else {}
	return "%s nodes %d static %.1f MB video %.1f MB objects %d draws %d prims %d %s" % [tag, Performance.get_monitor(Performance.OBJECT_NODE_COUNT),
		Performance.get_monitor(Performance.MEMORY_STATIC) / 1048576.0,
		Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0,
		Performance.get_monitor(Performance.RENDER_TOTAL_OBJECTS_IN_FRAME),
		Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME),
		Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME), st]


func _run() -> void:
	_build_town()
	_env()
	if args.has("plain"):
		_log("bake: %s" % [wp.bake()])
	else:
		_log("partition: %s" % [wp.partition()])
		if args.has("resident"):
			wp.streaming = true
			wp.streaming = false # loads every cell
	_log(_stats_line("after setup:"))
	if args.has("drain") and wp:
		var c0 := 0
		for i in wp.get_cell_count():
			if ResourceLoader.has_cached(wp.cells_data[i]["file"]):
				c0 += 1
		_log("cell scenes cached after setup: %d" % c0)
	var speed := float(args.get("speed", "30"))
	var every := int(args.get("every", "60"))
	var length := float(args.get("path", "3000"))
	var dt := 1.0 / 30.0
	var frames := int(length / speed / dt)
	_place(0.0)
	if not args.has("plain") and not args.has("resident"):
		wp.flush() # the start, as behind a loading screen
	for i in 3:
		await get_tree().process_frame
	if not args.has("plain"):
		wp.reset_streaming_stats()
	var mode := "plain" if args.has("plain") else ("resident" if args.has("resident") else "streamed")
	var usec: PackedInt64Array = []
	var cpu_usec: PackedInt64Array = []
	var proc: PackedFloat64Array = []
	var phys: PackedFloat64Array = []
	var unsettled_shots := 0
	var frame_ms: PackedFloat64Array = []
	var blas_builds: PackedInt64Array = []
	var tris_built: PackedInt64Array = []
	var vp := get_viewport().get_viewport_rid()
	var last := Time.get_ticks_usec()
	for f in frames + 1:
		_place(f * dt * speed)
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		if args.has("pt"):
			var V := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE
			blas_builds.append(RenderingServer.viewport_get_render_info(vp, V, RenderingServer.VIEWPORT_RENDER_INFO_RT_BLAS_BUILDS))
			tris_built.append(RenderingServer.viewport_get_render_info(vp, V, RenderingServer.VIEWPORT_RENDER_INFO_RT_TRIANGLES_BUILT))
		if f % every != 1: # the frame after a shot carries the PNG save
			frame_ms.append((now - last) / 1000.0)
		last = now
		if not args.has("plain"):
			var stt := wp.get_streaming_stats()
			usec.append(int(stt["last_usec"]))
			cpu_usec.append(int(stt.get("last_cpu_usec", 0)))
		proc.append(Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0)
		phys.append(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0)
		if f % every == 0:
			await RenderingServer.frame_post_draw
			var out := "%s_%s_%05d.png" % [args.get("out", "wp"), mode, f]
			get_viewport().get_texture().get_image().save_png(out)
			if not args.has("plain"):
				var st := wp.get_streaming_stats()
				if int(st["held_near"]) > 0:
					unsettled_shots += 1
				_log("frame %d x %.0f: %s" % [f, cam.position.x, st])
	if usec.size() > 0:
		var s := usec.duplicate()
		s.sort()
		var total := 0
		for u in s:
			total += u
		_log("update usec: mean %.0f, p50 %d, p99 %d, max %d over %d frames; shots with a held stand-in inside its switch distance %d" % [float(total) / s.size(), s[s.size() / 2], s[int(s.size() * 0.99)], s[s.size() - 1], s.size(), unsettled_shots])
		var cs := cpu_usec.duplicate()
		cs.sort()
		var ctotal := 0
		for u in cs:
			ctotal += u
		_log("update cpu usec (thread time, no preemption): mean %.0f, p50 %d, p99 %d, max %d" % [float(ctotal) / cs.size(), cs[cs.size() / 2], cs[int(cs.size() * 0.99)], cs[cs.size() - 1]])
	var p := proc.duplicate()
	p.sort()
	_log("process ms: p50 %.2f, p99 %.2f, max %.2f" % [p[p.size() / 2], p[int(p.size() * 0.99)], p[p.size() - 1]])
	var ph := phys.duplicate()
	ph.sort()
	_log("physics ms: p50 %.2f, p99 %.2f, max %.2f (%s)" % [ph[ph.size() / 2], ph[int(ph.size() * 0.99)], ph[ph.size() - 1], ProjectSettings.get_setting("physics/3d/physics_engine")])
	if ClassDB.class_exists("PhysX") and ClassDB.class_has_method("PhysX", "get_cooking_stats"):
		_log("physx cooking: %s" % [ClassDB.class_call_static("PhysX", "get_cooking_stats")])
	if blas_builds.size() > 0:
		var tb := tris_built.duplicate()
		tb.sort()
		var bb := blas_builds.duplicate()
		bb.sort()
		var busy := 0
		for t in tris_built:
			busy += 1 if t > 0 else 0
		_log("PT BLAS builds per frame: max %d, p99 %d; triangles built per frame: max %d, p99 %d, frames building %d of %d" % [bb[bb.size() - 1], bb[int(bb.size() * 0.99)], tb[tb.size() - 1], tb[int(tb.size() * 0.99)], busy, tb.size()])
		var worst := []
		for i in tris_built.size():
			if tris_built[i] > 0:
				worst.append([tris_built[i], i])
		worst.sort()
		worst.reverse()
		_log("worst frames (triangles, frame): %s" % [worst.slice(0, 8)])
	var fm := frame_ms.duplicate()
	fm.sort()
	_log("frame ms: p50 %.2f, p99 %.2f, max %.2f" % [fm[fm.size() / 2], fm[int(fm.size() * 0.99)], fm[fm.size() - 1]])
	print("RESULT frame_median_ms=%.3f frame_p99_ms=%.3f process_median_ms=%.3f process_p99_ms=%.3f" % [fm[fm.size() / 2], fm[int(fm.size() * 0.99)], p[p.size() / 2], p[int(p.size() * 0.99)]])
	_log(_stats_line("after path:"))
	if args.has("teleport") and not args.has("plain") and not args.has("resident"):
		var to := Vector3(cam.position.x - 1500.0, cam.position.y, cam.position.z + 400.0)
		cam.position = to
		var n := 1
		await get_tree().process_frame # resumes before the node's own update of this frame
		await get_tree().process_frame
		while not wp.is_settled() and n < 3000:
			cam.position = to
			await get_tree().process_frame
			n += 1
		_log("teleport 1.5 km: settled after %d frames (%.2f s at 30 fps); %s" % [n, n / 30.0, wp.get_streaming_stats()])
		if ClassDB.class_exists("PhysX") and ClassDB.class_has_method("PhysX", "get_cooking_stats"):
			_log("physx cooking after teleport: %s" % [ClassDB.class_call_static("PhysX", "get_cooking_stats")])
		if args.has("drain"):
			while wp.get_streaming_stats()["removing"] > 0 and n < 6000:
				await get_tree().process_frame
				n += 1
			_log("drained after %d frames" % n)
			var cached := 0
			var loaded := 0
			for i in wp.get_cell_count():
				if ResourceLoader.has_cached(wp.cells_data[i]["file"]):
					cached += 1
				if wp.get_cell_state(i) == 4:
					loaded += 1
			_log("cell scenes still cached: %d (cells loaded %d)" % [cached, loaded])
	get_tree().quit()
