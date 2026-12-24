extends Node3D
# HLOD3D on a generated town (docs/ideas/hlod.md): houses of a few materials, lamp posts as one MultiMesh per 128 m
# tile, a cutout fence on some houses. Each view is shot with the originals only, then again after bake(), in one run:
#
#   godot --path docs/bench/hlod --rendering-driver vulkan -- [options]
#     --houses=N        houses (4000)
#     --town=M          side of the square town in metres (2000)
#     --views=D,D,...   camera distances from the town's centre (200,1000,5000), --height=M up (40), looking at the centre
#     --res=WxH         (960x540)
#     --frames=N        frames before each shot and measure (60)
#     --no-stream       HLOD3D's baked impostor atlases stay resident (ImageTexture) instead of streaming
#     --dlss[=S]        raster through DLSS at scale S (0.667)
#     --stream-pin      streamed textures keep every mip (streaming max_lod 0), to tell streaming from the rest
#     --settle=N        frames for texture streaming's feedback before its flush, each shot (60)
#     --out=prefix      shots: prefix_off_D.png, prefix_on_D.png (hlod)
#     --cell=M --distance=M --levels=N --hull-distance=M   HLOD3D settings (128, 800, 2, 1100)
#     --unique          every house its own mesh (as a kit merged per house gives), not one of 8 shared kinds
#     --keep=N          HLOD3D.keep_instanced (16)
#     --occlusion       occlusion culling on (HLOD3D's occluders, after bake)
#     --bake-path=DIR   HLOD3D.bake_path; with --bake-only it bakes twice (the second loads the saved cells)
#     --pt [--spp=N]    path traced (waits for the path tracer before each shot)
#     --bake-only       bake and report, no views
#     --casters         after the bake, each view with cull_hidden_casters off (hc0) then on (hc1), no "off" views
#     --ground-tiles=M  the ground as M-metre tiles over the town and a margin (as a terrain's chunks), not one plane
#     --forest=N        a placed forest instead of the town (docs/ideas/impostors-hlod.md): N generated trees of
#                       --species=a,b,c TreeGenerator presets (0,1,4: oak, beech, spruce; --tree-variants=V each, 2) as
#                       single meshes, and --rocks=M boulders (400) of 4 generated kinds as MultiMesh tiles of 128 m;
#                       --tree-mesh=far (default: each species' far meshes, LOD 1 leaves) or full (generate(): LOD 0)
#     --pt-wait-max=S   with --pt, the longest wait (600 s) for the path tracer to be ready before each shot
#     --weather-wind=U  a WeatherMap3D with wind U m/s (8): the forest's motion bounds follow it (path traced far
#                       trees rest at their far levels and planes with rendering/pathtracing/mesh_lod)
#     --impostors=0     HLOD3D.impostors off (the forest merged per cell, as before impostors)
#     --fade=0          HLOD3D.impostor_fade off (originals pop to impostors at the switch; margin only hysteresis)
#     --dither=0        rendering/visibility_range/dithered_fade off (the fade goes through the transparent pass)
#     --sun-range=M     how far the sun's shadows reach (8000); with a long lens (--fov) a short range gives fine texels
#     --skip-off        no "off" views (only after the bake)
#     --no-bake         only the "off" views (for one-config-per-launch A/Bs with tools/perf_gate.py)
#   Each shot prints "RESULT frame_median_ms=... frame_p95_ms=..." over its measured frames (perf_gate reads the last).

var args := {}
var town: Node3D
var hlod: HLOD3D
var cam: Camera3D


func _log(s: String) -> void:
	print("[hlod] ", s)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	if args.has("no-stream"):
		# HLOD3D keeps its baked atlases resident (it reads this setting at bake; the streamer itself stays on).
		ProjectSettings.set_setting("rendering/textures/streaming/enabled", false)
	if args.has("stream-pin"):
		# Streamed textures stay whole (texture_budget's --pin): the same files with every mip resident.
		ProjectSettings.set_setting("rendering/textures/streaming/max_lod", 0)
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
	town = Node3D.new()
	town.name = "Town"
	hlod = HLOD3D.new()
	hlod.cell_size = float(args.get("cell", "128"))
	hlod.distance = float(args.get("distance", "800"))
	hlod.levels = int(args.get("levels", "2"))
	hlod.shadow_hull_distance = float(args.get("hull-distance", "1100"))
	hlod.keep_instanced = int(args.get("keep", "16"))
	hlod.bake_path = args.get("bake-path", "")
	add_child(hlod)
	hlod.add_child(town)
	var tris := 0
	for i in n:
		var m := MeshInstance3D.new()
		var k := rng.randi() % kinds.size()
		m.mesh = kinds[k].duplicate() if args.has("unique") else kinds[k]
		m.position = Vector3(rng.randf_range(-side * 0.5, side * 0.5), 0.0, rng.randf_range(-side * 0.5, side * 0.5))
		m.rotation.y = rng.randf() * TAU
		town.add_child(m)
		for s in m.mesh.get_surface_count():
			tris += m.mesh.surface_get_array_index_len(s) / 3
	# Lamp posts: one MultiMesh per 128 m tile, as a scatter tool would give.
	var post := CylinderMesh.new()
	post.top_radius = 0.08
	post.bottom_radius = 0.12
	post.height = 5.0
	post.radial_segments = 8
	post.material = _mat(Color(0.2, 0.2, 0.2), 9)
	var tiles := int(ceil(side / 128.0))
	for tx in tiles:
		for tz in tiles:
			var mm := MultiMesh.new()
			mm.transform_format = MultiMesh.TRANSFORM_3D
			mm.mesh = post
			mm.instance_count = 24
			for j in 24:
				mm.set_instance_transform(j, Transform3D(Basis(), Vector3(rng.randf_range(0, 128), 2.5, rng.randf_range(0, 128))))
			var mmi := MultiMeshInstance3D.new()
			mmi.multimesh = mm
			mmi.position = Vector3(-side * 0.5 + tx * 128.0, 0, -side * 0.5 + tz * 128.0)
			town.add_child(mmi)
	_log("town: %d houses, %d triangles, %d lamp tiles over %.0f m" % [n, tris, tiles * tiles, side])


func _build_forest() -> void:
	var n := int(args.get("forest", "600"))
	var side := float(args.get("town", "1500"))
	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	var kinds: Array[Mesh] = []
	var tris := 0
	var t0 := Time.get_ticks_msec()
	for p in args.get("species", "0,1,4").split(","):
		if args.get("tree-mesh", "far") == "full":
			for v in int(args.get("tree-variants", "2")):
				var g := TreeGenerator.new()
				g.preset = int(p)
				g.seed = 100 + v * 17 + int(p)
				kinds.append(g.generate())
		else:
			# The species' far meshes (what a field draws past near_leaf_range: LOD 1 leaves, area kept).
			var g := TreeGenerator.new()
			g.preset = int(p)
			g.seed = 100 + int(p)
			g.near_leaf_range = 30.0
			var sp: PlantSpecies = g.make_species(false, int(args.get("tree-variants", "2")))
			for m in TreeGenerator.get_living_meshes(sp):
				kinds.append(m)
	var rock_kinds: Array[Mesh] = []
	for v in 4:
		var rg := RockGenerator.new()
		rg.seed = 40 + v * 7
		rock_kinds.append(rg.generate())
	_log("forest kinds: %d trees, %d rocks generated in %d ms" % [kinds.size(), rock_kinds.size(), Time.get_ticks_msec() - t0])
	town = Node3D.new()
	town.name = "Forest"
	hlod = HLOD3D.new()
	hlod.cell_size = float(args.get("cell", "128"))
	hlod.distance = float(args.get("distance", "800"))
	hlod.levels = int(args.get("levels", "2"))
	hlod.shadow_hull_distance = float(args.get("hull-distance", "1100"))
	hlod.keep_instanced = int(args.get("keep", "16"))
	hlod.bake_path = args.get("bake-path", "")
	hlod.impostors = args.get("impostors", "1") != "0"
	hlod.impostor_fade = args.get("fade", "1") != "0"
	if args.get("dither", "1") == "0":
		ProjectSettings.set_setting("rendering/visibility_range/dithered_fade", false)
	add_child(hlod)
	hlod.add_child(town)
	if args.has("weather-wind"):
		# A weather map's wind: plants placed under HLOD3D get motion bounds from it (without one, the plant
		# shader's hard caps, too large for a far tree to rest in the path tracer).
		var wm := WeatherMap3D.new()
		wm.wind_speed = float(args.get("weather-wind", "8"))
		add_child(wm)
		wm.snap_to_settings()
	for i in n:
		var m := MeshInstance3D.new()
		m.mesh = kinds[rng.randi() % kinds.size()]
		m.position = Vector3(rng.randf_range(-side * 0.5, side * 0.5), 0.0, rng.randf_range(-side * 0.5, side * 0.5))
		m.rotation.y = rng.randf() * TAU
		var sc := rng.randf_range(0.85, 1.15)
		m.scale = Vector3(sc, sc, sc)
		town.add_child(m)
		tris += _tris(m.mesh)
	var rocks := int(args.get("rocks", "400"))
	var tiles := int(ceil(side / 128.0))
	var per_tile := maxi(rocks / maxi(tiles * tiles, 1), 1)
	for tx in tiles:
		for tz in tiles:
			for k in rock_kinds.size():
				var mm := MultiMesh.new()
				mm.transform_format = MultiMesh.TRANSFORM_3D
				mm.mesh = rock_kinds[k]
				var c := maxi(per_tile / rock_kinds.size(), 1)
				mm.instance_count = c
				for j in c:
					var box: AABB = rock_kinds[k].get_aabb()
					var size := rng.randf_range(1.5, 5.0) / maxf(box.size.x, box.size.z)
					var b := Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3(size, size, size))
					mm.set_instance_transform(j, Transform3D(b, Vector3(rng.randf_range(0, 128), -box.position.y * size * 0.7, rng.randf_range(0, 128))))
				var mmi := MultiMeshInstance3D.new()
				mmi.multimesh = mm
				mmi.position = Vector3(-side * 0.5 + tx * 128.0, 0, -side * 0.5 + tz * 128.0)
				town.add_child(mmi)
				tris += _tris(rock_kinds[k]) * c
	_log("forest: %d trees, %d rocks, %d triangles over %.0f m" % [n, rocks, tris, side])


func _tris(m: Mesh) -> int:
	var t := 0
	for s in m.get_surface_count():
		var il: int = m.surface_get_array_index_len(s)
		t += (il if il > 0 else m.surface_get_array_len(s)) / 3
	return t


func _env() -> void:
	var res: PackedStringArray = args.get("res", "960x540").split("x")
	var side := float(args.get("town", "1500" if args.has("forest") else "2000"))
	get_window().size = Vector2i(int(res[0]), int(res[1]))
	if args.has("dlss"):
		# DLSS at the given scale (its temporal resolve is what a dithered fade is made for).
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		get_viewport().scaling_3d_scale = float(args.get("dlss", "0.667")) if args.get("dlss", "") != "" else 0.667
	var ground_mat := _mat(Color(0.35, 0.42, 0.28), 10)
	var tile := float(args.get("ground-tiles", "0"))
	if tile > 0.0:
		# Tiles over the town and as much again round it, the rest as four wide strips (a terrain's quadtree nodes).
		var inner := side * 2.0
		var n := int(ceil(inner / tile))
		var tm := PlaneMesh.new()
		tm.size = Vector2(tile, tile)
		for z in n:
			for x in n:
				var g := MeshInstance3D.new()
				g.mesh = tm
				g.material_override = ground_mat
				g.position = Vector3((x + 0.5) * tile - n * tile * 0.5, 0, (z + 0.5) * tile - n * tile * 0.5)
				add_child(g)
		var half := n * tile * 0.5
		for r in [Rect2(-20000, -20000, 40000, 20000 - half), Rect2(-20000, half, 40000, 20000 - half), Rect2(-20000, -half, 20000 - half, half * 2.0), Rect2(half, -half, 20000 - half, half * 2.0)]:
			var g := MeshInstance3D.new()
			var pm := PlaneMesh.new()
			pm.size = r.size
			g.mesh = pm
			g.material_override = ground_mat
			g.position = Vector3(r.get_center().x, 0, r.get_center().y)
			add_child(g)
	else:
		var ground := MeshInstance3D.new()
		var plane := PlaneMesh.new()
		plane.size = Vector2(40000, 40000)
		ground.mesh = plane
		ground.material_override = ground_mat
		add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 150, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = float(args.get("sun-range", "8000"))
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
		e.pathtracing_sky_shader_enabled = true
		if args.has("spp"):
			ProjectSettings.set_setting("rendering/pathtracing/samples_per_pixel", int(args["spp"]))
	env.environment = e
	add_child(env)
	if args.has("debug-draw"):
		# Diagnosis: unshaded (albedo) or normal_buffer, for impostor against mesh.
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_UNSHADED if args["debug-draw"] == "unshaded" else Viewport.DEBUG_DRAW_NORMAL_BUFFER
	cam = Camera3D.new()
	cam.fov = float(args.get("fov", "60"))
	cam.far = 30000.0
	add_child(cam)


func _info(kind: int, what: int) -> int:
	return RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(), kind, what)


func _shot(tag: String, dist: float) -> void:
	var up := float(args.get("height", "40"))
	cam.position = Vector3(0, up, dist)
	cam.look_at(Vector3(0, 0.0 if up >= 40.0 else up * 0.5, 0))
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	var frames := int(args.get("frames", "60"))
	# Streamed textures (the baked impostor atlases): let mip feedback arrive and load every texture to its
	# target before measuring, so a shot shows the settled view (as texture_budget does).
	var ts: Object = Engine.get_singleton("TextureStreaming") if Engine.has_singleton("TextureStreaming") else null
	if ts:
		for i in int(args.get("settle", "60")):
			await RenderingServer.frame_post_draw
		for round in 3:
			ts.call("flush_texture_streaming")
			await ts.flush_completed
			for i in 10:
				await RenderingServer.frame_post_draw
	if args.has("pt"):
		# The path tracer: two traced frames (nothing is pending before the first has looked at the scene), then until
		# no pipeline, hit group or surface (a BLAS, a capture, a far level) is still on its way.
		var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
		var start := Time.get_ticks_msec()
		var waited := 0
		while waited < 2 or ((int(RenderingServer.get_rendering_not_ready_reasons()) & mask) != 0 and Time.get_ticks_msec() - start < float(args.get("pt-wait-max", "600")) * 1000.0):
			await RenderingServer.frame_post_draw
			waited += 1
		_log("path tracer %s after %d frames, %.1f s" % ["ready" if (int(RenderingServer.get_rendering_not_ready_reasons()) & mask) == 0 else "NOT ready", waited, (Time.get_ticks_msec() - start) / 1000.0])
	var cpu := 0.0
	var counted := 0
	var ft: Array[float] = []
	var last := Time.get_ticks_usec()
	for i in frames:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		if i >= frames / 2:
			cpu += RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu()
			counted += 1
			ft.append((now - last) / 1000.0)
		last = now
	ft.sort()
	var w := 0
	while args.has("pt") and RenderingServer.has_method("is_pathtracing_ready") and w < 400 and not RenderingServer.call("is_pathtracing_ready"):
		await get_tree().process_frame
		w += 1
	await RenderingServer.frame_post_draw
	var out := "%s_%s_%d.png" % [args.get("out", "hlod"), tag, int(dist)]
	get_viewport().get_texture().get_image().save_png(out)
	var V := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE
	var S := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW
	_log("%s at %d m: objects %d, primitives %d, draws %d; shadow objects %d, primitives %d, draws %d; cpu %.2f ms -> %s" % [tag, int(dist),
		_info(V, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME), _info(V, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME), _info(V, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME),
		_info(S, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME), _info(S, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME), _info(S, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME),
		cpu / maxi(counted, 1), out])
	_log("video memory %.1f MB%s" % [RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / 1.0e6,
		(", streamed textures resident %.1f MB" % (float(ts.call("get_memory_budget_bytes_used")) / 1.0e6)) if ts else ""])
	if not ft.is_empty():
		# Primitives drawn (raster) or traced (path tracer: per-record levels, planes and aggregates counted as traced).
		var prims := RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
		print("RESULT frame_median_ms=%.3f frame_p95_ms=%.3f render_cpu_ms=%.3f primitives=%d" % [ft[ft.size() / 2], ft[mini(int(ft.size() * 0.95), ft.size() - 1)], cpu / maxi(counted, 1), prims])


func _run() -> void:
	if args.has("forest"):
		_build_forest()
	else:
		_build_town()
	if args.has("bake-only"):
		var st := hlod.bake()
		_log("bake: %s" % [st])
		if hlod.bake_path != "":
			st = hlod.bake()
			_log("bake again: %s" % [st])
		get_tree().quit()
		return
	_env()
	var views: Array[float] = []
	for s in args.get("views", "200,1000,5000").split(","):
		views.append(float(s))
	if not args.has("casters") and not args.has("skip-off"):
		for d in views:
			await _shot("off", d)
	if args.has("no-bake"):
		get_tree().quit()
		return
	var st := hlod.bake()
	_log("bake: %s" % [st])
	if args.get("imp-shadows", "1") == "0":
		# Diagnosis: impostors cast no shadow.
		for c in hlod.get_node("HLODCells").get_children():
			if c is MultiMeshInstance3D and c.name.contains("_imp"):
				c.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	if args.has("imp-albedo"):
		# Diagnosis: replace the impostor shader's final albedo with a GLSL expression.
		for c in hlod.get_node("HLODCells").get_children():
			if c is MultiMeshInstance3D and c.name.contains("_imp"):
				var sm: ShaderMaterial = c.multimesh.mesh.surface_get_material(0)
				var sh := sm.shader
				sh.code = sh.code.replace("\tALBEDO = albedo;", "\tALBEDO = %s;" % args["imp-albedo"])
				break
	get_viewport().use_occlusion_culling = args.has("occlusion")
	for d in views:
		if args.has("casters"):
			ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/cull_hidden_casters", false)
			await _shot("hc0", d)
			ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/cull_hidden_casters", true)
			await _shot("hc1", d)
		else:
			await _shot("on", d)
	get_tree().quit()
