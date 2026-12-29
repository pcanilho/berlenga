# Geometry streaming gate (docs/ideas/geometry-streaming-pool.md "Steps"): two fields of distinct streamed rocks
# 1.5 km apart, drawn from their geometry pages (raster). The camera stands in field A, takes a still once settled,
# teleports to field B and counts the frames until streaming settles again, then takes a second still.
# run_gate.sh runs it with a pool big enough for everything and with a quarter of what the view needs, compares the
# stills (256 px crops) and prints the RESULT line. Arguments (after --):
#   --kinds=N        distinct rock meshes per field (default 12)
#   --segments=N     sphere segments of a rock (default 320)
#   --settle=N       frames in field A before its still and the teleport (default 120)
#   --after=N        frames in field B before its still (default 120)
#   --fat=0|1        72-byte vertices (tangents, colours, UV2, two custom streams) so groups outgrow 128 KB pages and
#                    split into page-filling runs: a page layout estimate that runs short shows as an overflow (default 1)
#   --omni=dp|cube   an omni light with shadows among field A's near rocks, in that shadow mode (default none)
#   --near=D         camera about D metres from the nearest rock's surface, looking at it (precision crops; default
#                    off: the standing view)
#   --xr=1           stereo multiview through the Native mobile XR interface (no headset needed)
#   --prepass=LIST   what the depth prepass writes beside the depth, any of normals,motion (ambient occlusion reads the
#                    normals; FSR 2 with every rock moving a hair a frame). Triangle IDs: BERLENGA_VIS_STATS=1
#   --wall=1         a wall of boulders before each field, with a gap: most of the rocks are hidden behind it
#   --copies=1       the rocks as MultiMeshes, one a kind (their clusters are culled, their copies are not), and small
#                    spheres that are not streamed, which the GPU culls copy by copy
#   --step=D         the camera steps D metres aside and back, one frame each, and FSR 2 gives the frame motion vectors:
#                    in every frame rocks come out from behind the wall, which the prepass's second phase has to draw
#                    (default 0)
#   --out=PREFIX     stills PREFIX_a.png and PREFIX_b.png (default user://gate)
# Prints GS_FEATURES (paged surfaces, their clusters tested against the depth pyramid and hidden) with each still,
# GS_TELEPORT when the camera moves (run_gate.sh counts the GEOMETRY_STREAMING lines after it), GS_STILL lines.
extends Node3D

var _args := {}
var _cam: Camera3D
var _omni: OmniLight3D
var _mover: Node3D # The camera, or the XR origin carrying the eyes.
var _moving: Array[MeshInstance3D] = [] # --prepass=motion: the rocks.
var _near_rock: MeshInstance3D # Field A's first rock of row 1 (--near).

func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)

func _rock(segments: int, seed: int, fat: bool) -> ArrayMesh:
	var sphere := SphereMesh.new()
	sphere.radial_segments = segments
	sphere.rings = segments / 2
	var arrays := sphere.get_mesh_arrays()
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var noise := FastNoiseLite.new()
	noise.seed = seed
	noise.fractal_octaves = 5
	noise.frequency = 1.6
	for i in verts.size():
		var v := verts[i]
		verts[i] = v * (1.0 + 0.35 * noise.get_noise_3dv(v * 2.0))
	arrays[Mesh.ARRAY_VERTEX] = verts
	arrays[Mesh.ARRAY_NORMAL] = null
	arrays[Mesh.ARRAY_TANGENT] = null
	if fat:
		var colors := PackedColorArray()
		var uv2 := PackedVector2Array()
		colors.resize(verts.size())
		uv2.resize(verts.size())
		for i in verts.size():
			var n := 0.5 + 0.5 * noise.get_noise_3dv(verts[i] * 5.0)
			colors[i] = Color(n, n, n)
			uv2[i] = Vector2(verts[i].x, verts[i].z) * 0.5
		arrays[Mesh.ARRAY_COLOR] = colors
		arrays[Mesh.ARRAY_TEX_UV2] = uv2
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var st := SurfaceTool.new()
	st.create_from(mesh, 0)
	st.generate_normals()
	if not fat:
		return st.commit()
	st.generate_tangents()
	# Two float RGBA custom streams on top: 72-byte vertices, so groups outgrow a page and split into page-filling runs.
	var out := st.commit_to_arrays()
	var count: int = out[Mesh.ARRAY_VERTEX].size()
	var custom := PackedFloat32Array()
	custom.resize(count * 4)
	for i in count:
		custom[i * 4] = float(i % 7) / 7.0
	out[Mesh.ARRAY_CUSTOM0] = custom
	out[Mesh.ARRAY_CUSTOM1] = custom
	var fat_mesh := ArrayMesh.new()
	fat_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, out, [], {}, (Mesh.ARRAY_CUSTOM_RGBA_FLOAT << Mesh.ARRAY_FORMAT_CUSTOM0_SHIFT) | (Mesh.ARRAY_CUSTOM_RGBA_FLOAT << Mesh.ARRAY_FORMAT_CUSTOM1_SHIFT))
	return fat_mesh

func _field(origin: Vector3, meshes: Array, mat: Material, seed: int) -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = seed
	var copies := {} # --copies: the rocks' transforms by mesh.
	for row in 4:
		for i in 16:
			var mi := MeshInstance3D.new()
			mi.mesh = meshes[(row * 16 + i) % meshes.size()]
			mi.material_override = mat
			var d := 3.0 * pow(1.22, i) # 3 m to about 60 m
			mi.position = origin + Vector3((row - 1.5) * 3.5 + rng.randf_range(-0.6, 0.6), 0.6, -d)
			mi.rotation = Vector3(rng.randf() * TAU, rng.randf() * TAU, 0)
			mi.scale = Vector3.ONE * (0.6 + 0.03 * d)
			if _arg("copies", "0") != "0":
				copies.get_or_add(mi.mesh, []).append(mi.transform)
				mi.free()
				continue
			add_child(mi)
			if "motion" in _arg("prepass", ""):
				_moving.append(mi)
			if origin == Vector3.ZERO and row == 1 and i == 0:
				_near_rock = mi
	for mesh: Mesh in copies:
		var multimesh := MultiMesh.new()
		multimesh.transform_format = MultiMesh.TRANSFORM_3D
		multimesh.mesh = mesh
		multimesh.instance_count = copies[mesh].size()
		for i in multimesh.instance_count:
			multimesh.set_instance_transform(i, copies[mesh][i])
		var node := MultiMeshInstance3D.new()
		node.multimesh = multimesh
		node.material_override = mat
		add_child(node)
	if not copies.is_empty():
		# Copies that are not streamed: the GPU culls them with a second prepass phase of its own.
		var spheres := MultiMesh.new()
		spheres.transform_format = MultiMesh.TRANSFORM_3D
		spheres.mesh = SphereMesh.new()
		spheres.instance_count = 1500
		for i in spheres.instance_count:
			spheres.set_instance_transform(i, Transform3D(Basis().scaled(Vector3.ONE * 0.3), origin + Vector3(rng.randf_range(-12, 12), rng.randf_range(0.1, 1.5), rng.randf_range(-30, -4))))
		var small := MultiMeshInstance3D.new()
		small.multimesh = spheres
		var moving := ShaderMaterial.new() # A shape of the shader's own: never drawn from pages.
		moving.shader = Shader.new()
		moving.shader.code = "shader_type spatial;\nvoid vertex() { VERTEX *= 1.0 + 0.1 * sin(VERTEX.y * 20.0); }\n"
		small.material_override = moving
		add_child(small)
	if _arg("wall", "0") != "0":
		for i in 12:
			if i == 6:
				continue # The gap.
			var boulder := MeshInstance3D.new()
			boulder.mesh = meshes[i % meshes.size()]
			boulder.material_override = mat
			boulder.position = origin + Vector3((i - 5.5) * 0.9, 0.9, -2.0)
			boulder.scale = Vector3(1.6, 3.6, 0.8)
			add_child(boulder)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(300, 300)
	ground.mesh = pm
	ground.position = origin + Vector3(0, 0, -60)
	add_child(ground)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var kinds := int(_arg("kinds", "12"))
	var segments := int(_arg("segments", "320"))
	var fat := _arg("fat", "1") != "0"
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.42, 0.38, 0.33)
	mat.roughness = 0.85
	var a_meshes := []
	var b_meshes := []
	for k in kinds:
		a_meshes.append(_rock(segments, 100 + k, fat))
		b_meshes.append(_rock(segments, 200 + k, fat))
	_field(Vector3.ZERO, a_meshes, mat, 11)
	_field(Vector3(1500, 0, 0), b_meshes, mat, 12)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 40, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 80.0
	add_child(sun)
	var omni_mode := _arg("omni", "")
	if omni_mode != "":
		var omni := OmniLight3D.new()
		omni.position = Vector3(0.5, 2.5, -7.0)
		omni.omni_range = 30.0
		omni.light_energy = 4.0
		omni.shadow_enabled = true
		omni.omni_shadow_mode = OmniLight3D.SHADOW_DUAL_PARABOLOID if omni_mode == "dp" else OmniLight3D.SHADOW_CUBE
		add_child(omni)
		_omni = omni
		sun.light_energy = 0.2
	_cam = Camera3D.new()
	_cam.position = Vector3(0, 1.6, 1.0)
	_cam.rotation_degrees = Vector3(-4, 0, 0)
	_cam.far = 400.0
	if _arg("near", "") != "":
		# The rock's surface lies within its displaced sphere: radius 0.5 scaled, noise adds up to 35%.
		var r := 0.5 * _near_rock.scale.x
		_cam.near = 0.01
		_cam.position = _near_rock.position + Vector3(0.0, 0.05, r * 1.35 + float(_arg("near", "1")))
		_cam.transform = _cam.transform.looking_at(_near_rock.position)
	add_child(_cam)
	_mover = _cam
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.45, 0.55, 0.75)
	env.ssao_enabled = "normals" in _arg("prepass", "")
	if "motion" in _arg("prepass", "") or float(_arg("step", "0")) != 0.0:
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	if _arg("xr", "0") != "0":
		var xr := XRServer.find_interface("Native mobile")
		if xr and xr.initialize():
			var origin := XROrigin3D.new()
			origin.transform = _cam.transform
			var eye := XRCamera3D.new()
			eye.far = _cam.far
			origin.add_child(eye)
			add_child(origin)
			_cam.current = false
			eye.current = true
			_mover = origin
			get_viewport().use_xr = true
			print("GS_XR on")
		else:
			print("GS_XR unavailable")
	_run.call_deferred()

func _process(_delta: float) -> void:
	if _mover:
		_mover.position.x += float(_arg("step", "0")) * (1.0 if Engine.get_process_frames() % 2 == 0 else -1.0)
	# Turned a hair every frame: the atlas redraws a positional light's shadow only when it changes, so the shadow
	# keeps up with the pages streaming in (the same frames in every run).
	if _omni:
		_omni.rotation.y += 0.0005
	for rock in _moving:
		rock.position.y += 0.00002

func _still(name: String) -> void:
	var path := _arg("out", "user://gate") + "_" + name + ".png"
	get_viewport().get_texture().get_image().save_png(path)
	print("GS_STILL %s %s" % [name, path])
	var counts := RenderingServer.get_perf_feature_counters() # Read back when asked for: the frames after bring them.
	for f in 6:
		await get_tree().process_frame
	counts = RenderingServer.get_perf_feature_counters()
	print("GS_FEATURES %s paged_surfaces=%d held_back=%d tested=%d hidden=%d small=%d ktris=%d two_phase=%d" % [name, counts.paged_surfaces, counts.page_clusters_held_back, counts.page_clusters_tested, counts.page_clusters_hidden, counts.page_clusters_small, counts.page_ktris_drawn, counts.prepass_two_phase])

func _run() -> void:
	for f in int(_arg("settle", "120")):
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	await _still("a")
	_mover.position += Vector3(1500, 0, 0)
	print("GS_TELEPORT")
	for f in int(_arg("after", "120")):
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	await _still("b")
	get_tree().quit()
