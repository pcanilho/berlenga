# Lamp shadow detail bench (docs/ideas/lamp-shadow-lod.md): a lamp draws its casters no finer than a texel of its own
# shadow map shows. The camera asks for full meshes (threshold 0, the top of the quality ladder) unless told otherwise.
# Three kinds of caster: rocks of about 147 k triangles (their cluster hierarchy cuts), small rocks with imported
# levels of detail, and a MultiMesh of those. One caster turns, so the lamp's moving layer draws every frame too.
#
# Two launches, then compare (a kept shadow would hold the first setting's detail within one launch):
#   godot --path docs/bench/lamp_shadow_detail --fixed-fps 60 -- --light=spot --lod=0 --out=/tmp/full.png
#   godot --path docs/bench/lamp_shadow_detail --fixed-fps 60 -- --light=spot --ref=/tmp/full.png --out=/tmp/lod.png
# Arguments (after --):
#   --light=spot|cube|dp|sun  the light (default spot): dp is an omni light's dual paraboloid
#   --lod=0|1         rendering/mesh_lod/lod_change/shadow_texel_lod (1)
#   --threshold=N     Viewport.mesh_lod_threshold (0)
#   --distance=N      metres from the lamp to the casters (6)
#   --view=wide|floor the whole scene, or the shadows' edges close up (wide)
#   --frames=N        frames before the still (120: a caster counts as moving for its first 90)
#   --out=FILE.png    the still
#   --ref=FILE.png    compares with it: LAMP_SHADOW_DETAIL psnr= max= pixels= (over 8 of 255)
# BERLENGA_MM_CULL_STATS=1 prints the triangles each shadow view keeps (MM_CLUSTERS_VIEW, MM_CULL_VIEW).
extends Node3D

var _args := {}
var _turning: Node3D

func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)

func _rock(segments: int, bumps: float, levels: bool) -> Mesh:
	var sphere := SphereMesh.new()
	sphere.radial_segments = segments
	sphere.rings = segments / 2
	var arrays := sphere.get_mesh_arrays()
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var noise := FastNoiseLite.new()
	noise.seed = 3
	noise.fractal_octaves = 5
	noise.frequency = 1.6
	for i in verts.size():
		verts[i] *= 1.0 + bumps * noise.get_noise_3dv(verts[i] * 2.0)
	arrays[Mesh.ARRAY_VERTEX] = verts
	arrays[Mesh.ARRAY_NORMAL] = null
	arrays[Mesh.ARRAY_TANGENT] = null
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var st := SurfaceTool.new()
	st.create_from(mesh, 0)
	st.index()
	st.generate_normals()
	if not levels:
		return st.commit()
	var imported := ImporterMesh.new()
	imported.add_surface(Mesh.PRIMITIVE_TRIANGLES, st.commit_to_arrays())
	imported.generate_lods(60.0, 25.0, [])
	return imported.get_mesh()

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	ProjectSettings.set_setting("rendering/mesh_lod/lod_change/shadow_texel_lod", _arg("lod", "1") != "0")
	get_viewport().mesh_lod_threshold = float(_arg("threshold", "0"))
	var distance := float(_arg("distance", "6"))
	var kind := _arg("light", "spot")

	var stone := StandardMaterial3D.new()
	stone.albedo_color = Color(0.5, 0.46, 0.4)
	stone.roughness = 0.9
	var heavy := _rock(384, 0.6, false)
	var small := _rock(62, 0.2, true)
	for i in 3:
		var mi := MeshInstance3D.new()
		mi.mesh = heavy
		mi.material_override = stone
		mi.scale = Vector3.ONE * 0.8
		mi.position = Vector3((i - 1) * 1.6, 0.9, -0.6)
		mi.rotation = Vector3(i, i * 2.0, 0)
		add_child(mi)
		if i == 1:
			_turning = mi
	for i in 5:
		var mi := MeshInstance3D.new()
		mi.mesh = small
		mi.material_override = stone
		mi.scale = Vector3.ONE * 0.35
		mi.position = Vector3((i - 2) * 0.9, 0.7, 0.8)
		mi.rotation = Vector3(i * 1.3, i, 0)
		add_child(mi)
	var many := MultiMesh.new()
	many.transform_format = MultiMesh.TRANSFORM_3D
	many.mesh = small
	many.instance_count = 200
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in many.instance_count:
		var b := Basis(Vector3(rng.randf(), rng.randf(), 0.3).normalized(), rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.06, 0.16))
		many.set_instance_transform(i, Transform3D(b, Vector3(rng.randf_range(-4, 4), rng.randf_range(0.1, 0.5), rng.randf_range(-3, 3))))
	var mm := MultiMeshInstance3D.new()
	mm.multimesh = many
	mm.material_override = stone
	add_child(mm)

	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(30, 30)
	ground.mesh = plane
	add_child(ground)

	var light: Light3D
	if kind == "sun":
		light = DirectionalLight3D.new()
		light.rotation_degrees = Vector3(-50, 35, 0)
		light.directional_shadow_max_distance = 30.0
	else:
		if kind == "spot":
			var s := SpotLight3D.new()
			s.spot_range = distance * 4.0
			s.spot_angle = 50.0
			light = s
		else:
			var o := OmniLight3D.new()
			o.omni_range = distance * 4.0
			o.omni_shadow_mode = OmniLight3D.SHADOW_CUBE if kind == "cube" else OmniLight3D.SHADOW_DUAL_PARABOLOID
			light = o
		light.light_energy = 1.2 * distance
	add_child(light)
	if kind != "sun":
		light.look_at_from_position(Vector3(0.6, 0.45, 0.5).normalized() * distance + Vector3(0, 0.7, 0), Vector3(0, 0.6, 0))
	light.shadow_enabled = true

	var cam := Camera3D.new()
	cam.fov = 50.0
	add_child(cam)
	if _arg("view", "wide") == "floor":
		cam.fov = 25.0
		cam.look_at_from_position(Vector3(-2.2, 2.0, 1.6), Vector3(-1.6, 0.0, -1.6))
	else:
		cam.look_at_from_position(Vector3(-2.5, 4.0, 5.5), Vector3(-0.4, 0.2, -0.5))
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.2, 0.22, 0.28)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	for f in int(_arg("frames", "120")):
		_turning.rotation.y += 0.02
		await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	image.convert(Image.FORMAT_RGB8)
	if _args.has("out"):
		image.save_png(_arg("out", ""))
	if _args.has("ref"):
		_compare(image, Image.load_from_file(_arg("ref", "")))
	get_tree().quit()

func _compare(image: Image, ref: Image) -> void:
	ref.convert(Image.FORMAT_RGB8)
	if ref.get_size() != image.get_size():
		print("LAMP_SHADOW_DETAIL FAIL: the reference is another size")
		return
	var a := image.get_data()
	var b := ref.get_data()
	var sum := 0.0
	var most := 0
	var over := 0
	for i in range(0, a.size(), 3):
		var worst := 0
		for c in 3:
			var d := absi(a[i + c] - b[i + c])
			sum += d * d
			worst = maxi(worst, d)
		most = maxi(most, worst)
		over += 1 if worst > 8 else 0
	var mse := sum / a.size()
	print("LAMP_SHADOW_DETAIL light=%s psnr=%.1f max=%d pixels=%d of %d" % [_arg("light", "spot"), 99.0 if mse == 0.0 else 10.0 * log(65025.0 / mse) / log(10.0), most, over, a.size() / 3])
