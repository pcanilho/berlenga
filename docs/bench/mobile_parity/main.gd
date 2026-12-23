# The larger features on Mobile against Forward+: the same scene drawn with both, to compare picture by picture
# (docs/bench/mobile_smoke covers the renderer's own features). One subject per launch, for software rendering:
#   hair      BaseMaterial3D's hair shading on spheres, dark to light, beside the same colours without it
#   strands   strand hair (HairGroom, HairMesh) on two heads: straight, and curly
#   impostor  HLOD3D's impostors: detailed shapes replaced by atlases baked with the renderer itself (render_material)
#   terrain   TerrainMaterial3D on a hill: layers by slope and height, and its shadow
#   water     PhysXWaterSurface3D (no PhysX needed) over a sloping bed, with a post through it
# godot --path docs/bench/mobile_parity --rendering-driver vulkan --rendering-method mobile --fixed-fps 30 -- [options]
#   --subject=NAME   one of the above (default hair)
#   --frames=N       frames before the still (default 20)
#   --night          an omni and a spot light instead of the sun
#   --out=FILE.png   the still
extends Node3D

var _args := {}
var _frame := 0
var _hlod: Node3D


func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_energy = 0.4
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	if _args.has("night"):
		env.background_energy_multiplier = 0.05
		var omni := OmniLight3D.new()
		omni.position = Vector3(-1.5, 2.0, 1.5)
		omni.omni_range = 8.0
		omni.shadow_enabled = true
		add_child(omni)
		var spot := SpotLight3D.new()
		spot.look_at_from_position(Vector3(2, 3, 2), Vector3.ZERO)
		spot.spot_range = 10.0
		spot.light_energy = 3.0
		spot.shadow_enabled = true
		add_child(spot)
	else:
		var sun := DirectionalLight3D.new()
		sun.rotation_degrees = Vector3(-40, 50, 0)
		sun.shadow_enabled = true
		sun.directional_shadow_max_distance = 100.0
		add_child(sun)
	var cam := Camera3D.new()
	cam.fov = 45.0
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 1.2, 4.0), Vector3(0, 0.2, 0))
	match _arg("subject", "hair"):
		"hair":
			_hair()
		"strands":
			cam.look_at_from_position(Vector3(0, 0.35, 0.75), Vector3(0, 0.2, 0))
			_strands()
		"impostor":
			cam.look_at_from_position(Vector3(0, 6, 60), Vector3(0, 1, 0))
			cam.fov = 12.0
			_impostor()
		"terrain":
			cam.look_at_from_position(Vector3(0, 7, 16), Vector3(0, 1, 0))
			_terrain()
		"water":
			cam.look_at_from_position(Vector3(0, 2.5, 7), Vector3(0, 0, 0))
			_water()


func _mesh(mesh: Mesh, material: Material, at: Vector3) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	mi.mesh = mesh
	mi.material_override = material
	mi.position = at
	add_child(mi)
	return mi


func _floor(size: float, y: float) -> void:
	var plane := PlaneMesh.new()
	plane.size = Vector2(size, size)
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.5, 0.5, 0.5)
	_mesh(plane, m, Vector3(0, y, 0))


func _hair() -> void:
	_floor(12, -0.5)
	for i in 4:
		for row in 2:
			var m := StandardMaterial3D.new()
			m.hair_enabled = row == 0
			m.hair_color_mode = BaseMaterial3D.HAIR_COLOR_MELANIN
			m.hair_melanin = 0.1 + 0.27 * i
			m.albedo_color = Color(0.5, 0.35, 0.2)
			m.roughness = 0.4
			_mesh(SphereMesh.new(), m, Vector3(i * 1.1 - 1.65, 0.0, -1.2 * row))


func _strands() -> void:
	_floor(4, 0.0)
	var scalp := Image.create(4, 64, false, Image.FORMAT_L8)
	for y in 64:
		for x in 4:
			scalp.set_pixel(x, y, Color.WHITE if y < 27 else Color.BLACK)
	for i in 2:
		var head := SphereMesh.new()
		head.radius = 0.1
		head.height = 0.22
		var skin := StandardMaterial3D.new()
		skin.albedo_color = Color(0.8, 0.6, 0.5)
		var at := Vector3(i * 0.4 - 0.2, 0.24, 0)
		_mesh(head, skin, at)
		var groom := HairGroom.new()
		groom.grow_on_mesh(head, 0, 1500, 0.26 if i == 0 else 0.12, 12, scalp, Vector3(0, 0.11, -0.03), 0.8, 0.7 if i == 0 else 0.15, 0.0 if i == 0 else 0.006, 0.0 if i == 0 else 45.0, 0.04, 7 + i)
		var strands := HairMesh.new()
		strands.groom = groom
		strands.root_width = 0.0015
		strands.tip_width = 0.0008
		var m := StandardMaterial3D.new()
		m.cull_mode = BaseMaterial3D.CULL_DISABLED
		m.hair_enabled = true
		m.hair_color_mode = BaseMaterial3D.HAIR_COLOR_MELANIN
		m.hair_melanin = 0.25 + 0.6 * i
		m.hair_direction = BaseMaterial3D.HAIR_DIRECTION_STRANDS
		_mesh(strands, m, at)


func _impostor() -> void:
	_floor(80, 0.0)
	_hlod = ClassDB.instantiate("HLOD3D")
	_hlod.cell_size = 64.0
	_hlod.distance = 20.0
	_hlod.levels = 1
	_hlod.impostor_fade = false
	_hlod.keep_instanced = 0
	add_child(_hlod)
	for i in 4:
		var torus := TorusMesh.new()
		torus.inner_radius = 0.5
		torus.outer_radius = 1.2
		torus.rings = 48
		torus.ring_segments = 24
		var ball := SphereMesh.new()
		ball.radius = 1.2
		ball.height = 2.4
		var m := StandardMaterial3D.new()
		m.albedo_color = [Color(0.8, 0.2, 0.1), Color(0.2, 0.6, 0.2), Color(0.8, 0.8, 0.8), Color(0.9, 0.7, 0.2)][i]
		m.metallic = 1.0 if i == 3 else 0.0
		m.roughness = 0.4
		var mi := MeshInstance3D.new()
		mi.mesh = torus if i % 2 == 0 else ball
		mi.material_override = m
		mi.position = Vector3(i * 3.0 - 4.5, 1.6, 0)
		mi.rotation_degrees = Vector3(60, 30 * i, 0)
		_hlod.add_child(mi)


func _noise(from: Color, to: Color, noise_seed: int) -> Texture2D:
	var img := Image.create(64, 64, false, Image.FORMAT_RGB8)
	var rng := RandomNumberGenerator.new()
	rng.seed = noise_seed
	for y in 64:
		for x in 64:
			img.set_pixel(x, y, from.lerp(to, rng.randf()))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)


func _terrain() -> void:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var n := 48
	for z in n + 1:
		for x in n + 1:
			var p := Vector2(x, z) / n * 24.0 - Vector2(12, 12)
			st.set_uv(Vector2(x, z) / n)
			st.add_vertex(Vector3(p.x, 4.0 * exp(-p.length_squared() / 18.0) + 0.3 * sin(p.x) * cos(p.y * 1.3), p.y))
	for z in n:
		for x in n:
			var a := z * (n + 1) + x
			for i in [a, a + 1, a + n + 1, a + 1, a + n + 2, a + n + 1]:
				st.add_index(i)
	st.generate_normals()
	st.generate_tangents()
	var m := TerrainMaterial3D.new()
	var colors := [Color(0.45, 0.42, 0.4), Color(0.5, 0.45, 0.38), Color(0.35, 0.22, 0.12), Color(0.6, 0.55, 0.4)]
	var i := 0
	for layer in ["rock", "scree", "soil", "alluvium"]:
		var l := TerrainMaterialLayer.new()
		l.albedo_texture = _noise(colors[i] * 0.7, colors[i] * 1.3, i + 1)
		m.set(layer + "_layer", l)
		i += 1
	_mesh(st.commit(), m, Vector3.ZERO)
	_mesh(BoxMesh.new(), StandardMaterial3D.new(), Vector3(5, 1.2, 5))


func _water() -> void:
	var bed := BoxMesh.new()
	bed.size = Vector3(24, 1, 24)
	var m := StandardMaterial3D.new()
	m.albedo_texture = _noise(Color(0.75, 0.65, 0.5), Color(0.45, 0.4, 0.3), 3)
	m.uv1_scale = Vector3(6, 6, 6)
	var slope := _mesh(bed, m, Vector3(0, -1.5, 0))
	slope.rotation_degrees = Vector3(6, 0, 0)
	var post := CylinderMesh.new()
	post.top_radius = 0.2
	post.bottom_radius = 0.2
	post.height = 4.0
	var red := StandardMaterial3D.new()
	red.albedo_color = Color(0.8, 0.2, 0.1)
	_mesh(post, red, Vector3(1.0, 0, 1))
	var water: Node3D = ClassDB.instantiate("PhysXWaterSurface3D")
	water.live_flow = false
	water.crest_sheets = false
	water.crest_spray = false
	water.shore_spray = false
	water.impact_spray = false
	for a in _args: # --node:PROPERTY=VALUE
		if a.begins_with("node:"):
			water.set(a.trim_prefix("node:"), str_to_var(_args[a]))
	add_child(water)


func _process(_delta: float) -> void:
	_frame += 1
	if _frame == 3 and _hlod:
		_hlod.bake()
		print("HLOD ", _hlod.get_stats())
	if _frame < int(_arg("frames", "20")):
		return
	set_process(false)
	await RenderingServer.frame_post_draw
	var err := get_viewport().get_texture().get_image().save_png(_arg("out", "user://parity.png"))
	print("MOBILE_PARITY done err=%d" % err)
	get_tree().quit()
